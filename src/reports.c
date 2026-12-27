/* SPDX-License-Identifier: GPL-3.0-or-later */
/* One display-thread producer and one network worker per game process.
 * No host connection unless the verified HTTPS transport was explicitly linked. */
#include "reports.h"

static int status = REPORTS_OFF;
int reports_status(void) { return status; }
static ReportUpdate update;
const ReportUpdate *reports_update(void) { return &update; }

#ifdef GCF_HTTPS
#include "https_post.h"
#include "reports/control.h"
#include "reports/identity.h"
#include "reports/wire.h"
#include <pthread.h>
#include <stdatomic.h>

#define SECOND UINT64_C(1000000)
enum Kind { IDLE, REPORT, SCREENSHOT, RELEASE };
static char identity[544], delivery[544];
static unsigned char pixels[REPORT_WIDTH * REPORT_HEIGHT * 3];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static bool started, queued, closing;
static _Atomic bool busy, cancel;

/* The display thread prepares the sample or the RGB buffer. After enqueue
 * only the worker touches the payload and response until it clears busy. */
static struct {
    enum Kind kind;
    ReportSample sample;
    uint64_t at;
    bool ok, configured;
    ReportControl cfg;
    ReportNotice notice;
    ReportUpdate update;
} job;

static struct Schedule {
    bool accepted, shots, taken;
    uint64_t now, start, next_report, next_shot, last_shot, expires,
             next_update, last_update;
    unsigned report_seconds, shot_seconds, ticket;
} schedule;
static unsigned sequence;

/* A server repeats a notice in every reply while it lasts. Show it once. */
static struct {
    ReportNotice next;
    int64_t shown[8];
    unsigned count;
} notices;

static void result(const char *step, int code)
{
    FILE *f = fopen(delivery, "w");
    if (f) {
        fprintf(f, "%s %d\n", step, code);
        fclose(f);
    }
}

/* The saved installation ID, then a session ID for this launch only. The
 * collector keeps one entry per session, so reusing one would overwrite the
 * previous launch and push out its screenshots. The second half of the saved
 * file was once a permanent session ID and is ignored. Every image must use
 * the same two IDs as its accepted ingest. */
static uint8_t tokens[32];
static ReportConsole console;
static bool identified;

static bool load_ids(void)
{
    if (identified) return true;
    identified=report_identity(identity,tokens) && random_bytes(tokens+16,16);
    if (identified) report_console(&console);
    return identified;
}

static void read_release(int code, const char *reply)
{
    ReportUpdate *u=&job.update;
    int64_t newer=0;
    char error[32]="";
    const ReportField fields[]={
        {.name="update",.number=&newer},
        {.name="latest",.text=u->latest,.size=sizeof u->latest},
        {.name="notes",.text=u->notes,.size=sizeof u->notes},
        {.name="error",.text=error,.size=sizeof error},
    };
    if (!report_fields(reply,fields,4)) return;
    if (code==503 && !strcmp(error,"not checked yet")) u->state=UPDATE_UNLISTED;
    if (code==200 && u->latest[0]) u->state=newer ? UPDATE_AVAILABLE : UPDATE_CURRENT;
}

static void post(void)
{
    static char reply[8192]; /* release notes can fill several KiB */
    char body[768], path[256];
    const char *type;
    const void *data;
    size_t size;
    job.ok=job.configured=false;
    job.notice.id=0;
    reply[0]=0;
    if (job.kind==RELEASE) {
        job.update=(ReportUpdate){.state=UPDATE_FAILED};
        int code=https_post(REPORT_DEFAULT_SERVER,443,"/api/v1/release","application/json",
                            REPORT_RELEASE,sizeof REPORT_RELEASE-1,reply,sizeof reply,&cancel);
        if (!cancel) read_release(code,reply);
        return;
    }
    if (job.kind==REPORT) {
        if (!load_ids()) {
            result("Identity error",errno);
            return;
        }
        strcpy(path,"/api/v1/ingest");
        type="application/json";
        data=body;
        size=report_json(body,sizeof body,job.sample,tokens,&console);
    } else {
        char ids[64];
        report_ids(ids,tokens);
        int n=snprintf(path,sizeof path,"/api/v1/screenshot?project=" GCF_REPORT_PROJECT
                       "&install=%.32s&session=%.32s&width=%d&height=%d&format=rgb24",
                       ids,ids+32,REPORT_WIDTH,REPORT_HEIGHT);
        if (n<=0 || n>=(int)sizeof path) return;
        type="application/octet-stream";
        data=pixels;
        size=sizeof pixels;
    }
    if (!size || cancel) return;
    int code=https_post(REPORT_DEFAULT_SERVER,443,path,type,data,size,reply,sizeof reply,&cancel);
    if (cancel) return;
    result(job.kind==REPORT ? "Report HTTPS" : "Screenshot HTTPS",code);
    job.ok=code>=200 && code<300;
    if (job.ok && job.kind==REPORT) {
        job.configured=report_controls(&job.cfg,reply);
        report_notice(&job.notice,reply);
    }
}

static void *worker(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&lock);
        while (!queued && !closing) pthread_cond_wait(&wake,&lock);
        bool stop=closing;
        queued=false;
        pthread_mutex_unlock(&lock);
        if (stop) break;
        if (!cancel) post();
        busy=false;
    }
    return NULL;
}

static void enqueue(enum Kind kind)
{
    if (!started) {
        started=pthread_create(&thread,NULL,worker,NULL)==0;
        if (!started) {
            status=REPORTS_FAILED;
            update.state=UPDATE_FAILED;
            return;
        }
    }
    job.kind=kind;
    job.at=schedule.now;
    if (kind==REPORT) status=REPORTS_PENDING;
    cancel=false;
    busy=true;
    pthread_mutex_lock(&lock);
    queued=true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

static void receive_notice(void)
{
    if (!job.notice.id) return;
    for (unsigned i=0;i<8;++i) if (notices.shown[i]==job.notice.id) return;
    notices.shown[notices.count++%8]=job.notice.id;
    notices.next=job.notice;
}

static void complete(void)
{
    if (cancel) return;
    if (job.kind==RELEASE) {
        bool failed=job.update.state==UPDATE_FAILED;
        if (failed) schedule.next_update=schedule.now+120*SECOND;
        /* A background check that fails keeps the last good answer. */
        if (!failed || update.state==UPDATE_CHECKING) update=job.update;
        return;
    }
    status=job.ok ? REPORTS_DELIVERED : REPORTS_FAILED;
    if (job.kind!=REPORT) return;
    receive_notice();
    schedule.accepted=job.ok;
    if (!job.configured) return;
    ReportControl cfg=job.cfg;
    if (cfg.interval>=5 && cfg.interval<=900) {
        schedule.report_seconds=(unsigned)cfg.interval;
        schedule.next_report=job.at+cfg.interval*SECOND;
    }
    if (!cfg.shot_interval || (cfg.shot_interval>=15 && cfg.shot_interval<=3600)) {
        schedule.shot_seconds=(unsigned)cfg.shot_interval;
        if (schedule.last_shot)
            schedule.next_shot=schedule.last_shot+cfg.shot_interval*SECOND;
    }
}

static void disable(void)
{
    cancel=true;
    schedule=(struct Schedule){0};
    status=REPORTS_OFF;
    update.state=UPDATE_OFF;
    notices.next.id=0;
}

void reports_check_update(void)
{
    if (status==REPORTS_OFF || (busy && job.kind==RELEASE) ||
        (schedule.last_update && schedule.now<schedule.last_update+10*SECOND)) return;
    schedule.next_update=schedule.now;
    update.state=UPDATE_CHECKING;
}

bool reports_notice(char *out, size_t size)
{
    if (!notices.next.id) return false;
    snprintf(out,size,"%s",notices.next.text);
    notices.next.id=0;
    return true;
}

void reports_init(const char *directory)
{
    if (started) reports_shutdown();
    disable();
    memset(&notices,0,sizeof notices);
    identity[0]=delivery[0]=0;
    if (!directory || !*directory || strlen(directory)>511) return;
    snprintf(identity,sizeof identity,"%s/report-id.bin",directory);
    snprintf(delivery,sizeof delivery,"%s/delivery.log",directory);
}

void reports_shutdown(void)
{
    disable();
    if (started) {
        pthread_mutex_lock(&lock);
        closing=true;
        pthread_cond_signal(&wake);
        pthread_mutex_unlock(&lock);
        pthread_join(thread,NULL);
        started=closing=queued=identified=false;
        busy=false;
    }
    job.kind=IDLE;
}

void reports_tick(bool enabled, bool shots, uint64_t now, unsigned fps,
                  unsigned height, unsigned pad_mask, uint32_t pc, int boot_status)
{
    if (!enabled) {
        if (status!=REPORTS_OFF) disable();
        return;
    }
    if (!*identity) { status=REPORTS_FAILED; return; }
    if (now<schedule.now) disable();
    if (status==REPORTS_OFF) {
        status=REPORTS_PENDING;
        schedule.start=now;
        schedule.next_report=now+5*SECOND;
        schedule.next_shot=now+10*SECOND;
        schedule.next_update=now+20*SECOND;
        update.state=UPDATE_CHECKING;
        schedule.report_seconds=60;
        schedule.shot_seconds=300;
    }
    schedule.now=now;
    schedule.shots=shots && boot_status==2;
    if (!schedule.shots) {
        schedule.ticket=0;
        if (job.kind==SCREENSHOT) cancel=true;
    }
    if (schedule.ticket && now>=schedule.expires) schedule.ticket=0;
    if (busy || schedule.ticket) return;
    if (job.kind!=IDLE) {
        complete();
        job.kind=IDLE;
    }
    if (now>=schedule.next_report) {
        schedule.next_report=now+schedule.report_seconds*SECOND;
        job.sample=(ReportSample){(unsigned)((now-schedule.start)/SECOND),fps,height,pad_mask,pc,boot_status};
        enqueue(REPORT);
        return;
    }
    if (now>=schedule.next_update) {
        schedule.last_update=now;
        schedule.next_update=now+1800*SECOND;
        enqueue(RELEASE);
        return;
    }
    if (!schedule.shots || !schedule.accepted || !schedule.shot_seconds || now<schedule.next_shot)
        return;
    schedule.last_shot=now;
    schedule.next_shot=now+schedule.shot_seconds*SECOND;
    schedule.expires=now+2*SECOND;
    schedule.taken=false;
    if (!++sequence) ++sequence;
    schedule.ticket=sequence;
}

unsigned reports_want_frame(unsigned char **rgb)
{
    if (!rgb || !schedule.ticket || schedule.taken) return 0;
    schedule.taken=true;
    *rgb=pixels;
    return schedule.ticket;
}

bool reports_pending(unsigned ticket)
{
    return ticket && ticket==schedule.ticket && schedule.taken;
}

void reports_finish_frame(unsigned ticket,bool success)
{
    if (!reports_pending(ticket)) return;
    schedule.ticket=0;
    if (success) enqueue(SCREENSHOT);
}

#else
void reports_init(const char *directory) { (void)directory; status=REPORTS_OFF; update.state=UPDATE_OFF; }
void reports_tick(bool enabled, bool shots, uint64_t now, unsigned fps,
                  unsigned height, unsigned pad_mask, uint32_t pc, int boot_status)
{
    (void)shots; (void)now; (void)fps; (void)height; (void)pad_mask; (void)pc; (void)boot_status;
    status=enabled ? REPORTS_OFFLINE : REPORTS_OFF;
    update.state=enabled ? UPDATE_OFFLINE : UPDATE_OFF;
}
void reports_check_update(void) {}
bool reports_notice(char *out, size_t size) { (void)out; (void)size; return false; }
unsigned reports_want_frame(unsigned char **rgb) { (void)rgb; return 0; }
bool reports_pending(unsigned ticket) { (void)ticket; return false; }
void reports_finish_frame(unsigned ticket,bool success) { (void)ticket; (void)success; }
void reports_shutdown(void) { status=REPORTS_OFF; update.state=UPDATE_OFF; }
#endif
