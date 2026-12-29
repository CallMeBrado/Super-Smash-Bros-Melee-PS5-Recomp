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
#include "reports/jpeg.h"
#include "reports/wire.h"
#include <pthread.h>
#include <stdatomic.h>

#define SECOND UINT64_C(1000000)
enum Kind { IDLE, REPORT, SCREENSHOT, RELEASE, POLL, LIVE_FRAME };
enum { POLL_SECONDS = 5, URGENT_SECONDS = 15, LIVE_REPORT_SECONDS = 3, LIVE_HOLD_SECONDS = 20 };
static char identity[544], delivery[544], crash[544];
/* One picture can be read back while the other is being sent. */
static unsigned char frames[2][REPORT_LIVE_WIDTH * REPORT_LIVE_HEIGHT * 3];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static bool started, queued, closing, hang_up;
static _Atomic bool busy, cancel;

/* The display thread prepares the sample or the RGB buffer. After enqueue
 * only the worker touches the payload and response until it clears busy. */
static struct {
    enum Kind kind;
    ReportSample sample;
    uint64_t at;
    const unsigned char *pixels;
    int width, height;
    bool keep, ok, configured, watched;
    ReportControl cfg;
    ReportLive live;
    ReportNotice notice;
    ReportUpdate update;
} job;

static struct Schedule {
    bool accepted, shots, taken, full; /* full while waiting for the worker */
    uint64_t now, start, next_report, next_shot, last_shot, expires,
             next_update, last_update, last_report, next_poll, next_live, live_until;
    unsigned report_seconds, shot_seconds, ticket;
    ReportLive live;
    enum Kind picture;
    unsigned char *pixels;
    int width, height;
} schedule;
static unsigned sequence;

/* Display thread only. */
static ReportDiagnostics diag;
static struct { unsigned frames, target; char stage[sizeof diag.stage]; } game;
static bool discarded; /* a crash report from when the logs were still on */

/* What a crash report needs, readable from the thread that crashes. */
static struct {
    pthread_mutex_t lock;
    bool on, saved, checked;
    ReportSample sample;
    char message[sizeof diag.issue];
} last = {.lock=PTHREAD_MUTEX_INITIALIZER};
static _Atomic bool noted;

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

static bool identify(void)
{
    pthread_mutex_lock(&last.lock);
    const bool ok=load_ids();
    pthread_mutex_unlock(&last.lock);
    return ok;
}

void reports_fatal(const char *message)
{
    static char body[REPORT_BODY];
    static ReportSample sample;
    char temp[sizeof crash+4];
    pthread_mutex_lock(&last.lock);
    if (last.on && *crash) {
        report_plain(last.message,sizeof last.message,message);
        noted=true;
        sample=last.sample;
        sample.crashed=true;
        report_error(&sample.diag,last.message);
        const size_t size=load_ids() ? report_json(body,sizeof body,&sample,tokens,&console) : 0;
        snprintf(temp,sizeof temp,"%s.tmp",crash);
        FILE *f=size ? fopen(temp,"wb") : NULL;
        if (f) {
            const bool ok=fwrite(body,1,size,f)==size;
            if (fclose(f)==0 && ok && rename(temp,crash)==0) last.saved=true;
            else remove(temp);
        }
    }
    pthread_mutex_unlock(&last.lock);
}

/* The last run ended with a crash. Its report goes out before the first one
 * of this run, and stays for the next start if the server is away. */
static void send_crash(void)
{
    static char body[REPORT_BODY];
    char reply[256];
    pthread_mutex_lock(&last.lock);
    const bool skip=last.checked || last.saved;
    last.checked=true;
    pthread_mutex_unlock(&last.lock);
    if (skip) return;
    FILE *f=fopen(crash,"rb");
    if (!f) return;
    const size_t size=fread(body,1,sizeof body,f);
    const bool whole=size && size<sizeof body && !ferror(f) && !memchr(body,0,size) && body[size-1]=='}';
    fclose(f);
    int code=400;
    if (whole) {
        body[size]=0;
        code=https_post(REPORT_DEFAULT_SERVER,443,"/api/v1/ingest","application/json",
                        body,size,reply,sizeof reply,&cancel);
    }
    if ((code>=200 && code<300) || code==400) remove(crash);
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

/* A picture path with the IDs of the accepted report. */
static bool picture_path(char *path, size_t size, const char *step, const char *format)
{
    char ids[64];
    report_ids(ids,tokens);
    int n=snprintf(path,size,"/api/v1/%s?project=" GCF_REPORT_PROJECT
                   "&install=%.32s&session=%.32s&width=%d&height=%d&format=%s",
                   step,ids,ids+32,job.width,job.height,format);
    return n>0 && (size_t)n<size;
}

static void post(void)
{
    static unsigned char jpeg[sizeof frames[0]/2];
    static char reply[8192]; /* release notes can fill several KiB */
    char body[REPORT_BODY], path[256];
    const char *type;
    const void *data;
    size_t size;
    job.ok=job.configured=job.watched=false;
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
        if (!identify()) {
            result("Identity error",errno);
            return;
        }
        send_crash();
        if (cancel) return;
        strcpy(path,"/api/v1/ingest");
        type="application/json";
        data=body;
        size=report_json(body,sizeof body,&job.sample,tokens,&console);
    } else if (job.kind==POLL) {
        char ids[64];
        report_ids(ids,tokens);
        strcpy(path,"/api/v1/poll");
        type="application/json";
        data=body;
        size=(size_t)snprintf(body,sizeof body,"{\"project\":\"" GCF_REPORT_PROJECT
                              "\",\"install\":\"%.32s\",\"session\":\"%.32s\"}",ids,ids+32);
    } else if (job.kind==LIVE_FRAME) {
        if (!picture_path(path,sizeof path,"live","jpeg")) return;
        type="image/jpeg";
        data=jpeg;
        size=report_jpeg(job.pixels,(uint32_t)job.width,(uint32_t)job.height,55,jpeg,sizeof jpeg);
    } else {
        if (!picture_path(path,sizeof path,"screenshot","rgb24")) return;
        type="application/octet-stream";
        data=job.pixels;
        size=(size_t)job.width*(size_t)job.height*3;
    }
    if (!size || cancel) return;
    int code=(job.keep ? https_post_keep : https_post)
        (REPORT_DEFAULT_SERVER,443,path,type,data,size,reply,sizeof reply,&cancel);
    if (cancel) return;
    if (job.kind==REPORT || job.kind==SCREENSHOT)
        result(job.kind==REPORT ? "Report HTTPS" : "Screenshot HTTPS",code);
    job.ok=code>=200 && code<300;
    if (!job.ok || job.kind==SCREENSHOT) return;
    job.watched=report_live(&job.live,reply);
    if (job.kind==REPORT) job.configured=report_controls(&job.cfg,reply);
    if (job.kind!=LIVE_FRAME) report_notice(&job.notice,reply);
}

static void *worker(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&lock);
        while (!queued && !closing && !hang_up) pthread_cond_wait(&wake,&lock);
        bool stop=closing,work=queued,drop=hang_up;
        queued=hang_up=false;
        pthread_mutex_unlock(&lock);
        if (stop || drop) https_close();
        if (stop) break;
        if (!work) continue;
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
    /* Checks and live pictures share one connection. A handshake for each
     * would cost more than the request. */
    job.keep=kind==POLL || kind==LIVE_FRAME || (kind==REPORT && schedule.now<schedule.live_until);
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

/* Every reply says whether the maintainer is still watching. Stop on the first
 * that does not, and after a while without any reply. */
static void receive_live(void)
{
    if (job.kind==POLL && !job.ok) schedule.next_poll=schedule.now+30*SECOND;
    if (!job.ok) return;
    schedule.live_until=job.watched ? job.at+LIVE_HOLD_SECONDS*SECOND : 0;
    if (job.watched) schedule.live=job.live;
    if (job.kind!=POLL) schedule.next_poll=schedule.now+POLL_SECONDS*SECOND;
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
    if (job.kind!=SCREENSHOT) receive_live();
    if (job.kind==LIVE_FRAME) return;
    if (job.kind==POLL) {
        if (job.ok) receive_notice();
        return;
    }
    status=job.ok ? REPORTS_DELIVERED : REPORTS_FAILED;
    if (job.kind!=REPORT) return;
    receive_notice();
    schedule.accepted=job.ok;
    if (job.ok) report_alerts_sent(&diag,job.sample.diag.used);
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
    diag=(ReportDiagnostics){0};
    pthread_mutex_lock(&last.lock);
    last.on=false;
    pthread_mutex_unlock(&last.lock);
    status=REPORTS_OFF;
    update.state=UPDATE_OFF;
    notices.next.id=0;
    if (!started) return;
    pthread_mutex_lock(&lock);
    hang_up=true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

static void offer_picture(enum Kind kind, int width, int height)
{
    schedule.picture=kind;
    schedule.width=width;
    schedule.height=height;
    schedule.expires=schedule.now+2*SECOND;
    schedule.taken=false;
    schedule.pixels=frames[busy && job.pixels==frames[0]];
    if (!++sequence) ++sequence;
    schedule.ticket=sequence;
}

static bool shot_due(void)
{
    return schedule.shot_seconds && schedule.now>=schedule.next_shot;
}

static bool live_due(void)
{
    return schedule.now<schedule.live_until && schedule.now>=schedule.next_live;
}

static void offer_live(void)
{
    /* Keep the average rate when the display cannot hit each time exactly. */
    const uint64_t period=SECOND/(uint64_t)schedule.live.fps,next=schedule.next_live+period;
    schedule.next_live=next>schedule.now ? next : schedule.now+period;
    const bool large=schedule.live.height>=REPORT_LIVE_HEIGHT;
    offer_picture(LIVE_FRAME,large ? REPORT_LIVE_WIDTH : REPORT_WIDTH,
                  large ? REPORT_LIVE_HEIGHT : REPORT_HEIGHT);
}

static void send_picture(void)
{
    schedule.full=false;
    if (schedule.picture==LIVE_FRAME && schedule.now>=schedule.live_until) return;
    job.pixels=schedule.pixels;
    job.width=schedule.width;
    job.height=schedule.height;
    enqueue(schedule.picture);
}

void reports_game(unsigned frames, unsigned target, const char *stage)
{
    game.frames=frames;
    game.target=target;
    snprintf(game.stage,sizeof game.stage,"%s",stage);
}

void reports_problem(const char *message) { report_error(&diag,message); }

/* Runs on every displayed frame. Skip a turn rather than wait for the disk. */
static void share_sample(ReportSample sample)
{
    if (pthread_mutex_trylock(&last.lock)) return;
    last.on=true;
    if (noted) {
        /* The runtime recorded a fatal error and the game still runs. */
        noted=false;
        report_error(&diag,last.message);
    }
    sample.diag=diag;
    last.sample=sample;
    pthread_mutex_unlock(&last.lock);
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
    identity[0]=delivery[0]=crash[0]=0;
    game.frames=game.target=game.stage[0]=0;
    last.saved=last.checked=discarded=noted=false;
    if (!directory || !*directory || strlen(directory)>511) return;
    snprintf(identity,sizeof identity,"%s/report-id.bin",directory);
    snprintf(delivery,sizeof delivery,"%s/delivery.log",directory);
    snprintf(crash,sizeof crash,"%s/crash-report.pending",directory);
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
        started=closing=queued=hang_up=identified=false;
        busy=false;
    }
    job.kind=IDLE;
    /* The game survived that error and closed normally. */
    if (last.saved) remove(crash);
    last.saved=false;
}

void reports_tick(bool enabled, bool shots, uint64_t now, unsigned fps,
                  unsigned height, unsigned pad_mask, uint32_t pc, int boot_status)
{
    if (!enabled) {
        if (status!=REPORTS_OFF) {
            disable();
            discarded=false;
        }
        if (!discarded && *crash) remove(crash);
        discarded=true;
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
    report_measure(&diag,now,boot_status==2,game.frames,game.target,game.stage);
    const ReportSample sample={.uptime=(unsigned)((now-schedule.start)/SECOND),.fps=fps,.render_height=height,
                               .pad_mask=pad_mask,.pc=pc,.boot_status=boot_status};
    share_sample(sample);
    schedule.shots=shots && boot_status==2;
    if (!schedule.shots) {
        schedule.ticket=0;
        schedule.full=false;
        schedule.live_until=0;
        if (job.kind==SCREENSHOT || job.kind==LIVE_FRAME) cancel=true;
    }
    if (schedule.ticket && now>=schedule.expires) schedule.ticket=0;
    if (busy) {
        if (schedule.shots && schedule.accepted && !schedule.ticket && !schedule.full &&
            live_due() && !shot_due()) offer_live();
        return;
    }
    if (job.kind!=IDLE) {
        complete();
        job.kind=IDLE;
    }
    const bool live=now<schedule.live_until;
    const bool urgent=diag.urgent && schedule.accepted && now>=schedule.last_report+URGENT_SECONDS*SECOND;
    if (now>=schedule.next_report || urgent ||
        (live && now>=schedule.last_report+LIVE_REPORT_SECONDS*SECOND)) {
        schedule.last_report=now;
        schedule.next_report=now+schedule.report_seconds*SECOND;
        diag.urgent=false;
        job.sample=sample;
        job.sample.diag=diag;
        enqueue(REPORT);
        return;
    }
    if (now>=schedule.next_update) {
        schedule.last_update=now;
        schedule.next_update=now+1800*SECOND;
        enqueue(RELEASE);
        return;
    }
    if (schedule.full) {
        send_picture();
        return;
    }
    if (schedule.ticket || !schedule.shots || !schedule.accepted) return;
    if (shot_due()) {
        schedule.last_shot=now;
        schedule.next_shot=now+schedule.shot_seconds*SECOND;
        offer_picture(SCREENSHOT,REPORT_WIDTH,REPORT_HEIGHT);
    } else if (live_due()) {
        offer_live();
    } else if (!live && now>=schedule.next_poll) {
        schedule.next_poll=now+POLL_SECONDS*SECOND;
        enqueue(POLL);
    }
}

unsigned reports_want_frame(unsigned char **rgb, int *width, int *height)
{
    if (!rgb || !schedule.ticket || schedule.taken) return 0;
    schedule.taken=true;
    *rgb=schedule.pixels;
    *width=schedule.width;
    *height=schedule.height;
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
    if (!success) return;
    schedule.full=true;
    /* A reply that has not been read yet goes first. */
    if (!busy && job.kind==IDLE) send_picture();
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
void reports_game(unsigned frames, unsigned target, const char *stage) { (void)frames; (void)target; (void)stage; }
void reports_problem(const char *message) { (void)message; }
void reports_fatal(const char *message) { (void)message; }
void reports_check_update(void) {}
bool reports_notice(char *out, size_t size) { (void)out; (void)size; return false; }
unsigned reports_want_frame(unsigned char **rgb, int *width, int *height)
{
    (void)rgb; (void)width; (void)height;
    return 0;
}
bool reports_pending(unsigned ticket) { (void)ticket; return false; }
void reports_finish_frame(unsigned ticket,bool success) { (void)ticket; (void)success; }
void reports_shutdown(void) { status=REPORTS_OFF; update.state=UPDATE_OFF; }
#endif
