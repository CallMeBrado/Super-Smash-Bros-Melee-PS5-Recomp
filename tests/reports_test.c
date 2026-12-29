// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the production scheduler and worker. Only HTTPS is replaced.
#include "reports.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define SEC UINT64_C(1000000)
static char directory[] = "build/reports-test-XXXXXX";

static void tick(uint64_t now, bool enabled, bool shots, int boot)
{
    reports_tick(enabled, shots, now, 120, 2160, 0x85, 0x80004000, boot);
}

static void no_ticket(void)
{
    unsigned char *p = NULL;
    int w, h;
    assert(!reports_want_frame(&p, &w, &h) && !reports_pending(0));
}

#ifdef GCF_HTTPS
#include "https_post.h"
#include "reports/control.h"
#include "reports/identity.h"
#include "reports/wire.h"
#include <pthread.h>
#include <stdatomic.h>

static pthread_t display;
static char id_path[128], log_path[128], crash_path[128], install[33], session[33], previous[33];
static atomic_uint ingests, images, cancelled, checks, polls, live, kept, closes;
static atomic_uint crashes;
static char report[REPORT_BODY], crash_report[REPORT_BODY]; /* the newest of each */
static atomic_int crash_code = 200;
static atomic_int live_height;
static atomic_int response, release_code = 200;
static _Atomic(const char *) controls;
static _Atomic(const char *) watching = "{\"ok\":true}"; /* poll and picture replies */
static atomic_int live_code = 200;
static atomic_bool live_hold; /* the server has not answered yet */
static _Atomic(const char *) release = "{\"ok\":true,\"update\":0,\"latest\":\"1.0.0\",\"notes\":\"\"}";
enum { WAIT_FOR_CANCEL = -1 };
static uint64_t check_due;
static bool capture = true;

/* The saved file supplies the installation ID and never changes. A session ID
 * lasts from reports_init to shutdown, and the file never holds it. */
static void check_identity(const char *used)
{
    static uint8_t first[32];
    uint8_t bytes[32];
    char ids[64];
    assert(report_identity(id_path, bytes));
    report_ids(ids, bytes);
    if (!install[0]) {
        memcpy(first, bytes, sizeof first);
        memcpy(install, ids, 32);
    }
    assert(!memcmp(first, bytes, sizeof first));
    if (!session[0]) memcpy(session, used, 32);
    assert(strspn(session, "0123456789abcdef") == 32 && !memcmp(used, session, 32));
    assert(memcmp(session, ids, 32) && memcmp(session, ids + 32, 32) && memcmp(session, previous, 32));
}

/* Every start must report a session the last one did not use. */
static void launch(void)
{
    memcpy(previous, session, sizeof previous);
    session[0] = 0;
    reports_init(directory);
}

static int reply_with(int code, const char *body, char *reply, size_t capacity, const _Atomic bool *cancel)
{
    if (code == WAIT_FOR_CANCEL) {
        for (int i = 0; i < 3000 && !*cancel; ++i) usleep(1000);
        assert(*cancel);
        ++cancelled;
        return 0;
    }
    assert(strlen(body) < capacity);
    strcpy(reply, body);
    return code;
}

int https_post(const char *host, unsigned port, const char *path, const char *type,
               const void *data, size_t length, char *reply, size_t capacity, const _Atomic bool *cancel)
{
    assert(!pthread_equal(display, pthread_self()));
    assert(!strcmp(host, REPORT_DEFAULT_SERVER) && port == 443 && cancel);
    int code = response;
    const char *body = controls;
    char expected[256];
    if (!strcmp(path, "/api/v1/ingest")) {
        assert(!strcmp(type, "application/json") && length == strlen(data) && length < REPORT_BODY);
        if (strstr(data, "\"state\":\"crashed\"")) {
            /* From the last run, so before the first report of this one. */
            assert(!ingests);
            strcpy(crash_report, data);
            ++crashes;
            strcpy(reply, "{\"interval\":5,\"notice_id\":77,\"notice\":\"Not for this run\"}");
            return crash_code;
        }
        strcpy(report, data);
        const char *used = strstr(data, "\"session\":\"");
        assert(used);
        check_identity(used + 11);
        snprintf(expected, sizeof expected, "{\"project\":\"" GCF_REPORT_PROJECT
                 "\",\"install\":\"%.32s\",\"session\":\"%.32s\",\"version\":\""
                 GCF_REPORT_VERSION "\",\"platform\":\"PS5\",\"firmware\":\"\",\"hardware\":\"\"",
                 install, session);
        assert(!strncmp(data, expected, strlen(expected)));
        assert(strstr(data, "\"state\":\"in game\",\"detail\":\"120 fps, 2160p, 2 pads\""));
        assert(strstr(data, "boot=2 pc=0x80004000 fps=120 render=2160p pads=2\\n\"}"));
        /* Either nothing to say, or whole alert lines before that one. */
        assert(strstr(data, "\"log\":\"boot=2 ") || strstr(data, "\"log\":\"[Alert] "));
        if (!ingests) assert(strstr(data, "\"uptime\":5,"));
        ++ingests;
    } else if (!strcmp(path, "/api/v1/release")) {
        /* Only the title and its version. No IDs. */
        assert(!strcmp(type, "application/json") && length == strlen(data));
        assert(!strcmp(data, "{\"project\":\"" GCF_REPORT_PROJECT "\",\"version\":\"" GCF_REPORT_VERSION "\"}"));
        if (code != WAIT_FOR_CANCEL) code = release_code;
        body = release;
        ++checks;
    } else {
        snprintf(expected, sizeof expected, "/api/v1/screenshot?project=" GCF_REPORT_PROJECT
                 "&install=%.32s&session=%.32s&width=480&height=270&format=rgb24", install, session);
        assert(!strcmp(path, expected) && !strcmp(type, "application/octet-stream"));
        assert(length == 480 * 270 * 3);
        const unsigned char *rgb = data;
        for (size_t i = 0; i < length; ++i) assert(rgb[i] == (unsigned char)i);
        ++images;
    }
    return reply_with(code, body, reply, capacity, cancel);
}

void https_close(void) { ++closes; }

/* Polls, live pictures and the reports sent while live share a connection. */
int https_post_keep(const char *host, unsigned port, const char *path, const char *type,
                    const void *data, size_t length, char *reply, size_t capacity, const _Atomic bool *cancel)
{
    char expected[256];
    ++kept;
    if (!strcmp(path, "/api/v1/ingest"))
        return https_post(host, port, path, type, data, length, reply, capacity, cancel);
    assert(!pthread_equal(display, pthread_self()));
    assert(!strcmp(host, REPORT_DEFAULT_SERVER) && port == 443 && cancel);
    if (!strcmp(path, "/api/v1/poll")) {
        snprintf(expected, sizeof expected, "{\"project\":\"" GCF_REPORT_PROJECT
                 "\",\"install\":\"%.32s\",\"session\":\"%.32s\"}", install, session);
        assert(!strcmp(type, "application/json") && length == strlen(data) && !strcmp(data, expected));
        ++polls;
    } else {
        const int height = live_height, width = height * 16 / 9;
        snprintf(expected, sizeof expected, "/api/v1/live?project=" GCF_REPORT_PROJECT
                 "&install=%.32s&session=%.32s&width=%d&height=%d&format=jpeg", install, session, width, height);
        assert(!strcmp(path, expected) && !strcmp(type, "image/jpeg"));
        const unsigned char *jpeg = data;
        assert(length > 600 && jpeg[0] == 0xff && jpeg[1] == 0xd8 && jpeg[length - 1] == 0xd9);
        ++live;
        for (int i = 0; i < 3000 && live_hold && !*cancel; ++i) usleep(1000);
    }
    return reply_with(live_code, watching, reply, capacity, cancel);
}

/* A poll due at the same time has to finish before anything else can start. */
static void at(uint64_t now)
{
    tick(now, true, capture, 2);
    usleep(500);
    tick(now, true, capture, 2);
}

static void wait_count(atomic_uint *counter, unsigned n)
{
    for (int i = 0; i < 3000 && *counter < n; ++i) usleep(1000);
    assert(*counter == n);
}

static void settle(uint64_t now, unsigned reports, int status)
{
    for (int i = 0; i < 3000; ++i) {
        at(now);
        /* A first check still in flight would hold back the next screenshot. */
        if (ingests == reports && reports_status() == status &&
            (now < check_due || reports_update()->state != UPDATE_CHECKING)) return;
        usleep(1000);
    }
    fprintf(stderr, "At %llu us expected %u ingests and status %d, got %u and %d\n",
            (unsigned long long)now, reports, status, (unsigned)ingests, reports_status());
    abort();
}

static void start(const char *config, int code)
{
    launch();
    assert(reports_status() == REPORTS_OFF);
    ingests = images = cancelled = checks = polls = live = kept = 0;
    controls = config;
    response = code;
    check_due = 20 * SEC;
    at(0);
    at(5 * SEC - 1);
    assert(!ingests && reports_status() == REPORTS_PENDING);
    no_ticket();
    settle(5 * SEC, 1, code >= 200 && code < 300 ? REPORTS_DELIVERED : REPORTS_FAILED);
    at(10 * SEC - 1);
    no_ticket();
}

static unsigned take(void)
{
    unsigned char *p = NULL;
    int w, h;
    assert(!reports_want_frame(NULL, &w, &h));
    unsigned ticket = reports_want_frame(&p, &w, &h);
    assert(ticket && p && reports_pending(ticket) && w == REPORT_WIDTH && h == REPORT_HEIGHT);
    no_ticket();
    reports_finish_frame(ticket + 1, true);
    assert(reports_pending(ticket));
    for (size_t i = 0; i < REPORT_WIDTH * REPORT_HEIGHT * 3; ++i) p[i] = (unsigned char)i;
    return ticket;
}

static void defaults(void)
{
    start("{}", 200);
    tick(10 * SEC, true, false, 2);
    no_ticket();
    tick(10 * SEC, true, true, 1);
    no_ticket();
    at(10 * SEC);
    unsigned ticket = take();
    response = 503;
    reports_finish_frame(ticket, true);
    reports_finish_frame(ticket, true);
    settle(10 * SEC, 1, REPORTS_FAILED);
    assert(images == 1 && !reports_pending(ticket));
    response = 200;
    for (unsigned i = 1; i <= 5; ++i) {
        uint64_t due = (5 + i * 60) * SEC;
        at(due - 1);
        assert(ingests == i && reports_status() != REPORTS_PENDING);
        settle(due, i + 1, REPORTS_DELIVERED);
    }
    at(310 * SEC - 1);
    no_ticket();
    at(310 * SEC);
    reports_finish_frame(take(), true);
    wait_count(&images, 2);
    reports_shutdown();
}

static void cadence(void)
{
    start("{\"interval\":5,\"shot_interval\":15}", 201);
    settle(10 * SEC, 2, REPORTS_DELIVERED);
    unsigned ticket = take();
    at(12 * SEC - 1);
    assert(reports_pending(ticket));
    at(12 * SEC);
    assert(!reports_pending(ticket));
    reports_finish_frame(ticket, true);
    settle(25 * SEC - 1, 3, REPORTS_DELIVERED);
    no_ticket();
    at(25 * SEC);
    unsigned next = take();
    assert(next != ticket);
    reports_finish_frame(next, false);
    reports_shutdown();
    assert(!images);

    start("{\"interval\":900,\"shot_interval\":3600}", 200);
    at(10 * SEC);
    ticket = take();
    tick(11 * SEC, true, false, 2);
    assert(!reports_pending(ticket));
    reports_finish_frame(ticket, true);
    for (unsigned i = 1; i <= 4; ++i) {
        uint64_t due = (5 + i * 900) * SEC;
        at(due - 1);
        assert(ingests == i && reports_status() == REPORTS_DELIVERED);
        no_ticket();
        settle(due, i + 1, REPORTS_DELIVERED);
    }
    at(3610 * SEC - 1);
    no_ticket();
    at(3610 * SEC);
    ticket = take();
    tick(3610 * SEC, true, true, 1);
    assert(!reports_pending(ticket));
    reports_shutdown();
    assert(!images);

    start("{\"shot_interval\":0}", 200);
    at(10 * SEC);
    no_ticket();
    settle(65 * SEC, 2, REPORTS_DELIVERED);
    no_ticket();
    reports_shutdown();
}

static void failures(void)
{
    start("{\"interval\":5,\"shot_interval\":15}", 0);
    at(10 * SEC);
    no_ticket();
    assert(ingests == 1 && reports_status() == REPORTS_FAILED);
    response = 403;
    settle(65 * SEC, 2, REPORTS_FAILED);
    no_ticket();
    controls = "{\"interval\":4,\"shot_interval\":3601}";
    response = 200;
    settle(125 * SEC, 3, REPORTS_DELIVERED);
    reports_finish_frame(take(), false);
    at(185 * SEC - 1);
    assert(ingests == 3 && reports_status() == REPORTS_DELIVERED);
    no_ticket();
    controls = "{\"shot_interval\":0,\"shot_interval\":15}";
    settle(185 * SEC, 4, REPORTS_DELIVERED);
    settle(425 * SEC, 5, REPORTS_DELIVERED);
    reports_finish_frame(take(), false);
    reports_shutdown();
    assert(!images);
}

/* Switching logs off and on continues the session. A relaunch does not. */
static void sessions(void)
{
    char before[33];
    start("{}", 200);
    memcpy(before, session, sizeof before);
    tick(20 * SEC, false, true, 2);
    assert(reports_status() == REPORTS_OFF);
    check_due = 41 * SEC;
    at(21 * SEC);
    settle(26 * SEC, 2, REPORTS_DELIVERED);
    assert(!strcmp(before, session));
    reports_shutdown();
    start("{}", 200);
    assert(strcmp(before, session));
    reports_shutdown();
}

static void wait_update(uint64_t now, unsigned n, int state)
{
    for (int i = 0; i < 3000; ++i) {
        at(now);
        if (checks == n && reports_update()->state == state) return;
        usleep(1000);
    }
    fprintf(stderr, "At %llu us expected %u checks and state %d, got %u and %d\n",
            (unsigned long long)now, n, state, (unsigned)checks, reports_update()->state);
    abort();
}

static void updates(void)
{
    const ReportUpdate *u = reports_update();
    assert(u->state == UPDATE_OFF);
    capture = false; /* An untaken screenshot would hold back the checks. */
    start("{}", 200);
    assert(!checks && u->state == UPDATE_CHECKING);
    reports_check_update();
    release = "{\"ok\": true, \"update\": 1, \"latest\": \"2.10.0\", \"notes\": \"- One \\\"two\\\"\\n- caf\\u00e9 \\\\ \\ttab\"}";
    wait_update(10 * SEC, 1, UPDATE_AVAILABLE);
    assert(!strcmp(u->latest, "2.10.0") && !strcmp(u->notes, "- One \"two\"\n- caf? \\  tab"));
    /* Asking again too soon changes nothing. */
    reports_check_update();
    assert(u->state == UPDATE_AVAILABLE);
    /* A background failure keeps the answer. One the player asked for shows. */
    release_code = 0;
    settle(1809 * SEC, 2, REPORTS_DELIVERED);
    at(1810 * SEC);
    wait_count(&checks, 2);
    settle(1870 * SEC, 3, REPORTS_DELIVERED);
    assert(u->state == UPDATE_AVAILABLE && checks == 2);
    reports_check_update();
    wait_update(1871 * SEC, 3, UPDATE_FAILED);
    assert(reports_status() == REPORTS_DELIVERED);
    /* A failure is retried after two minutes. */
    release_code = 200;
    release = "{\"ok\":true,\"update\":0,\"latest\":\"2.10.0\",\"notes\":\"\"}";
    settle(1991 * SEC - 1, 4, REPORTS_DELIVERED);
    assert(checks == 3);
    wait_update(1991 * SEC, 4, UPDATE_CURRENT);
    static const struct { int code; const char *body; int state; } bad[] = {
        {503, "{\"error\": \"not checked yet\"}", UPDATE_UNLISTED},
        {503, "<html>", UPDATE_FAILED},
        {200, "{\"ok\":true,\"update\":1}", UPDATE_FAILED},
        {200, "{\"latest\":\"3\",\"update\":\"1\"}", UPDATE_FAILED},
        {400, "{\"error\":\"bad project\"}", UPDATE_FAILED},
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        const uint64_t now = (2002 + 11 * i) * SEC;
        at(now);
        release_code = bad[i].code;
        release = bad[i].body;
        reports_check_update();
        wait_update(now, 5 + i, bad[i].state);
    }
    tick(2100 * SEC, false, true, 2);
    assert(u->state == UPDATE_OFF);
    reports_check_update();
    assert(u->state == UPDATE_OFF);
    reports_shutdown();
    capture = true;
    release_code = 200;
    release = "{\"ok\":true,\"update\":0,\"latest\":\"1.0.0\",\"notes\":\"\"}";
}

static void notices_once(void)
{
    char text[128] = "";
    const char *first = "{\"ok\": true, \"interval\": 5, \"notice_id\": 1001002003, \"notice\": \"Say \\\"hi\\\"\\nnow \\u2019\"}";
    assert(!reports_notice(text, sizeof text));
    start(first, 200);
    /* It waits until the display takes it, then never repeats in this run. */
    settle(10 * SEC, 2, REPORTS_DELIVERED);
    assert(reports_notice(text, sizeof text) && !strcmp(text, "Say \"hi\" now ?"));
    settle(15 * SEC, 3, REPORTS_DELIVERED);
    assert(!reports_notice(text, sizeof text));
    controls = "{\"interval\":5,\"notice_id\":7,\"notice\":\"Next\"}";
    settle(20 * SEC, 4, REPORTS_DELIVERED);
    assert(reports_notice(text, sizeof text) && !strcmp(text, "Next"));
    controls = first;
    settle(25 * SEC, 5, REPORTS_DELIVERED);
    assert(!reports_notice(text, sizeof text));
    /* A malformed notice is ignored and leaves the timing in charge. */
    static const char *const bad[] = {
        "{\"interval\":5,\"notice_id\":0,\"notice\":\"zero\"}", "{\"interval\":5,\"notice_id\":8}",
        "{\"interval\":5,\"notice\":\"no id\"}", "{\"interval\":5,\"notice_id\":9,\"notice\":null}",
        "{\"interval\":5,\"notice_id\":\"9\",\"notice\":\"text id\"}",
        "{\"interval\":5,\"notice_id\":9,\"notice\":\"a\",\"notice\":\"b\"}",
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        controls = bad[i];
        settle((30 + 5 * i) * SEC, 6 + i, REPORTS_DELIVERED);
        assert(!reports_notice(text, sizeof text));
    }
    /* Text inside a notice cannot change the timing, and long text is cut. */
    static char longest[600];
    snprintf(longest, sizeof longest, "{\"interval\":5,\"notice_id\":11,\"notice\":\"\\\",\\\"interval\\\":900%0300d\"}", 0);
    controls = longest;
    settle(60 * SEC, 12, REPORTS_DELIVERED);
    settle(65 * SEC, 13, REPORTS_DELIVERED);
    assert(reports_notice(text, sizeof text) && strlen(text) == 127 && !strncmp(text, "\",\"interval\":9", 14));
    /* Switching logs off drops a waiting notice. A relaunch shows it again. */
    controls = "{\"interval\":5,\"notice_id\":12,\"notice\":\"Wait\"}";
    settle(70 * SEC, 14, REPORTS_DELIVERED);
    tick(71 * SEC, false, true, 2);
    assert(!reports_notice(text, sizeof text));
    reports_shutdown();
    start(first, 200);
    assert(reports_notice(text, sizeof text) && !strncmp(text, "Say", 3));
    reports_shutdown();
}

static void console(void)
{
    ReportConsole c;
    report_describe(&c, " 7.20 ", 0x07200001, "100-000000575   ");
    assert(!strcmp(c.firmware, "7.20") && !strcmp(c.hardware, "soc 100-000000575"));
    ReportSample s = {UINT32_MAX, UINT32_MAX, UINT32_MAX, 15, UINT32_MAX, INT32_MIN, false, (ReportDiagnostics){0}};
    s.diag.fps10 = s.diag.target = s.diag.low = s.diag.freezes = s.diag.errors = s.diag.still = UINT32_MAX;
    memset(s.diag.stage, 's', sizeof s.diag.stage - 1);
    memset(s.diag.issue, 'i', sizeof s.diag.issue - 1);
    memset(s.diag.alerts, 'a', sizeof s.diag.alerts - 1);
    const uint8_t ids[32] = {0};
    char body[REPORT_BODY];
    assert(report_json(body, sizeof body, &s, ids, &c));
    assert(strstr(body, "\"firmware\":\"7.20\",\"hardware\":\"soc 100-000000575\",\"state\":\"stopped\""));
    report_describe(&c, "  ", 0x07200001, "");
    assert(!strcmp(c.firmware, "7.20") && !c.hardware[0]);
    report_describe(&c, "", 0, " ");
    assert(!c.firmware[0] && !c.hardware[0]);
    report_describe(&c, "a\"\\\n\x80", 0, "b\",\"x\":\"");
    assert(!strcmp(c.firmware, "a????") && !strcmp(c.hardware, "soc b?,?x?:?"));
    /* The longest console and project names still fit in the report buffer. */
    char longest[101] = {0};
    memset(longest, 'x', 100);
    report_describe(&c, longest, 0, longest);
    assert(strlen(c.firmware) == 31 && strlen(c.hardware) == 67);
    size_t size = report_json(body, sizeof body, &s, ids, &c);
    assert(size && size + 40 - strlen(GCF_REPORT_PROJECT) + 10 - strlen(GCF_REPORT_VERSION) < sizeof body);
    report_console(&c);
    assert(!c.firmware[0] && !c.hardware[0]);
}

/* Ticks once a second, with the game's frame counter. */
static unsigned game_frames;
static void run(unsigned from, unsigned to, unsigned fps, unsigned target, const char *stage)
{
    for (unsigned s = from; s <= to; ++s) {
        reports_game(game_frames += fps, target, stage);
        at(s * SEC);
        usleep(1000);
    }
}

static void problems(void)
{
    char before[33];
    capture = false;
    start("{\"shot_interval\":0}", 200);
    assert(strstr(report, "\"diag\":{\"stage\":\"\",\"fps\":0.0,\"target\":0,") && !strstr(report, "[Alert]"));
    /* A place is worth a line, not a report of its own. */
    run(10, 19, 60, 60, "Baby Park");
    assert(ingests == 1);
    /* Five slow seconds are, 15 seconds after the last report at the earliest. */
    run(20, 26, 30, 60, "Baby Park");
    settle(26 * SEC, 2, REPORTS_DELIVERED);
    assert(strstr(report, "\"stage\":\"Baby Park\",\"fps\":30.0,\"target\":60,\"low_fps\":1,\"stalls\":0,\"errors\":0,\"slow\":true,"));
    assert(strstr(report, "[Alert] Baby Park | Now here\\n[Alert] Baby Park | Low FPS for 5 seconds: 30.0 of 60\\nboot=2"));
    /* The lines go once. The counts stay. */
    reports_problem("First \"fixed\" message");
    reports_problem("Second message");
    run(27, 38, 60, 60, "Baby Park");
    assert(ingests == 2);
    response = 503;
    run(39, 42, 60, 60, "Baby Park");
    settle(42 * SEC, 3, REPORTS_FAILED);
    assert(!strstr(report, "Low FPS for 5 seconds: 30.0 of 60\\n") && strstr(report, "\"low_fps\":1,"));
    /* A server that is away is not hurried, and gets the lines later. */
    reports_problem("Third message");
    run(43, 98, 60, 60, "Baby Park");
    assert(ingests == 3);
    response = 200;
    run(99, 102, 60, 60, "Baby Park");
    settle(102 * SEC, 4, REPORTS_DELIVERED);
    assert(strstr(report, "\"[Alert] Baby Park | First  fixed  message\\n[Alert] Baby Park | Second message\\n"
                          "[Alert] Baby Park | FPS recovered\\n[Alert] Baby Park | Third message\\nboot=2"));
    assert(strstr(report, "\"errors\":3,\"slow\":false,") && strstr(report, "\"last_issue\":\"Third message\"}"));

    /* A crash is saved for the next start, with this run's session. */
    memcpy(before, session, sizeof before);
    assert(access(crash_path, F_OK));
    reports_fatal("call_indirect: no function at 80001234\n(\"x\")");
    assert(!access(crash_path, R_OK) && !crashes);
    char kept[REPORT_BODY] = "";
    FILE *f = fopen(crash_path, "rb");
    assert(f && fread(kept, 1, sizeof kept - 1, f) && !fclose(f));
    /* The game closed normally after all: nothing to send. */
    reports_shutdown();
    assert(access(crash_path, F_OK));
    f = fopen(crash_path, "wb");
    assert(f && fputs(kept, f) >= 0 && !fclose(f));
    /* The server is away for the first start and answers the second. */
    crash_code = 0;
    start("{}", 200);
    assert(crashes == 1 && !access(crash_path, F_OK));
    reports_shutdown();
    crash_code = 200;
    start("{}", 200);
    assert(crashes == 2 && access(crash_path, F_OK) && !strcmp(crash_report, kept));
    char text[128];
    assert(!reports_notice(text, sizeof text));
    snprintf(text, sizeof text, "\"session\":\"%s\"", before);
    assert(strstr(crash_report, text) && strcmp(before, session));
    assert(strstr(crash_report, "\"stage\":\"Baby Park\"") && strstr(crash_report, "\"errors\":4,"));
    assert(strstr(crash_report, "\"last_issue\":\"call_indirect: no function at 80001234 ( x )\"}"));
    reports_shutdown();
    start("{}", 200);
    assert(crashes == 2);

    /* An error the game survives is reported in the same run. */
    reports_fatal("DMA runs past main memory");
    settle(21 * SEC, 2, REPORTS_DELIVERED);
    assert(strstr(report, "\"state\":\"in game\"") && strstr(report, "[Alert] DMA runs past main memory\\n"));
    /* Switching the logs off deletes the file, and none is written while off. */
    assert(!access(crash_path, F_OK));
    tick(22 * SEC, false, false, 2);
    assert(access(crash_path, F_OK));
    reports_fatal("Off");
    assert(access(crash_path, F_OK));
    reports_shutdown();
    /* Also when they are off from the start. */
    f = fopen(crash_path, "wb");
    assert(f && fputs(kept, f) >= 0 && !fclose(f));
    launch();
    tick(0, false, false, 2);
    assert(access(crash_path, F_OK));
    reports_shutdown();
    /* A damaged file is dropped. */
    f = fopen(crash_path, "wb");
    assert(f && fputs("{\"project\":", f) >= 0 && !fclose(f));
    start("{}", 200);
    assert(crashes == 2 && access(crash_path, F_OK));
    reports_shutdown();
    capture = true;
}

static void cancellation(void)
{
    launch();
    ingests = images = cancelled = 0;
    response = WAIT_FOR_CANCEL;
    at(0);
    at(5 * SEC);
    wait_count(&ingests, 1);
    at(65 * SEC);
    no_ticket();
    tick(66 * SEC, false, true, 2);
    wait_count(&cancelled, 1);
    assert(ingests == 1 && reports_status() == REPORTS_OFF);
    reports_shutdown();

    for (int shutdown = 0; shutdown < 2; ++shutdown) {
        start("{}", 200);
        at(10 * SEC);
        response = WAIT_FOR_CANCEL;
        reports_finish_frame(take(), true);
        wait_count(&images, 1);
        if (!shutdown) {
            tick(11 * SEC, true, false, 2);
            wait_count(&cancelled, 1);
        }
        reports_shutdown();
        assert(cancelled == 1 && reports_status() == REPORTS_OFF);
    }
}

/* Offer the next live picture, drawn as a gradient, and wait for its upload. */
static void live_picture(uint64_t now, int height)
{
    unsigned char *p = NULL;
    int w = 0, h = 0;
    unsigned ticket = 0;
    const unsigned before = live;
    for (int i = 0; i < 3000 && !ticket; ++i) {
        tick(now, true, true, 2);
        ticket = reports_want_frame(&p, &w, &h);
        if (!ticket) usleep(1000);
    }
    assert(ticket && h == height && w == height * 16 / 9);
    for (int i = 0; i < w * h * 3; ++i) p[i] = (unsigned char)(i / 3 % w * 255 / w);
    live_height = height;
    reports_finish_frame(ticket, true);
    /* It may have to wait for a report that is on its way. */
    for (int i = 0; i < 3000 && live == before; ++i) at(now);
    assert(live == before + 1);
    /* Let its reply in, or the next picture is asked for while this one is sent. */
    usleep(30000);
}

/* Let a finished job settle at the same moment and check nothing was offered. */
static void quiet(uint64_t now)
{
    const unsigned p = polls, l = live, r = ingests;
    for (int i = 0; i < 5; ++i) at(now);
    no_ticket();
    assert(polls == p && live == l && ingests == r);
}

/* The collector answers every request the same way while someone watches. */
static void watch(const char *reply) { controls = watching = reply; }

static void live_view(void)
{
    static const char on[] = "{\"ok\": true, \"live\": 1, \"live_fps\": 5, \"live_h\": 720, \"shot_interval\": 0}";
    static const char light[] = "{\"ok\":true,\"live\":1,\"live_fps\":1,\"live_h\":270,\"shot_interval\":0}";
    static const char off[] = "{\"ok\":true,\"shot_interval\":0}";
    char text[128];

    /* Nobody is watching: a small question every five seconds, no pictures. */
    start(off, 200);
    watch(off);
    for (unsigned i = 1; i <= 3; ++i) {
        at((5 + 5 * i) * SEC - 1);
        no_ticket();
        assert(polls == i - 1);
        at((5 + 5 * i) * SEC);
        wait_count(&polls, i);
    }
    /* No questions while the game is not visible. */
    tick(26 * SEC, true, false, 2);
    tick(27 * SEC, true, true, 1);
    assert(polls == 3 && !live);
    /* Get the update check out of the way. */
    settle(28 * SEC, 1, REPORTS_DELIVERED);
    quiet(28 * SEC);
    /* Someone starts watching. Five pictures a second at most. */
    watch(on);
    at(33 * SEC);
    live_picture(33 * SEC, 720);
    quiet(33 * SEC + SEC / 5 - 1);
    live_picture(33 * SEC + SEC / 5, 720);
    /* Status follows every three seconds, on the same connection. */
    settle(36 * SEC, 3, REPORTS_DELIVERED);
    assert(kept == polls + live + 2);
    live_picture(36 * SEC, 720);
    settle(39 * SEC, 4, REPORTS_DELIVERED);
    /* The viewer picks the light mode. */
    watch(light);
    live_picture(39 * SEC, 720);
    live_picture(40 * SEC, 270);
    quiet(40 * SEC + SEC / 5 - 1); /* still in step with the faster rate */
    /* The first reply that says nobody is watching ends it. */
    watch(off);
    live_picture(41 * SEC, 270);
    quiet(41 * SEC);
    const unsigned asked = polls;
    quiet(46 * SEC - 1);
    at(46 * SEC);
    wait_count(&polls, asked + 1);
    quiet(47 * SEC);

    /* A lost live picture never marks the last report as failed. Without any
     * reply everything stops within twenty seconds. */
    watch(on);
    at(51 * SEC);
    live_picture(51 * SEC, 720);
    live_code = response = 0;
    live_picture(52 * SEC, 720);
    live_picture(53 * SEC, 720);
    assert(reports_status() == REPORTS_DELIVERED);
    settle(54 * SEC, 6, REPORTS_FAILED);
    quiet(56 * SEC);
    settle(57 * SEC, 7, REPORTS_FAILED);
    settle(70 * SEC, 8, REPORTS_FAILED);
    quiet(74 * SEC);
    watch(off);
    live_code = response = 200;
    settle(130 * SEC, 9, REPORTS_DELIVERED);

    /* Opening the settings menu stops the picture that is on its way. */
    watch(on);
    at(135 * SEC);
    live_picture(135 * SEC, 720);
    live_code = WAIT_FOR_CANCEL;
    live_picture(136 * SEC, 720);
    tick(136 * SEC + 1, true, false, 2);
    wait_count(&cancelled, 1);
    live_code = 200;
    tick(137 * SEC, true, false, 2);
    quiet(137 * SEC);
    /* So does the switch, which also closes the connection. */
    at(142 * SEC);
    live_picture(142 * SEC, 720);
    const unsigned closed = closes;
    tick(143 * SEC, false, true, 2);
    no_ticket();
    wait_count(&closes, closed + 1);
    assert(reports_status() == REPORTS_OFF);
    reports_shutdown();

    /* A message can arrive with a question. */
    watching = "{\"ok\":true,\"notice_id\":21,\"notice\":\"Quick\"}";
    start("{\"shot_interval\":0}", 200);
    at(10 * SEC);
    wait_count(&polls, 1);
    at(11 * SEC);
    assert(reports_notice(text, sizeof text) && !strcmp(text, "Quick"));
    /* A server without Live View is asked less often. */
    live_code = 404;
    at(15 * SEC);
    wait_count(&polls, 2);
    at(16 * SEC);
    settle(45 * SEC - 1, 1, REPORTS_DELIVERED);
    assert(polls == 2);
    at(46 * SEC);
    wait_count(&polls, 3);
    reports_shutdown();
    live_code = 200;
    watching = off;

    ReportLive l;
    assert(report_live(&l, "{\"live\":2}") && l.fps == 1 && l.height == 270);
    assert(report_live(&l, "{\"live\":1,\"live_fps\":60,\"live_h\":2160}") && l.fps == 15 && l.height == 720);
    static const char *const bad[] = {off, "", "{\"live\":0}", "{\"live\":11}", "{\"live\":\"1\"}",
        "{\"live\":1,\"live\":1}", "{\"notice\":\"\\\"live\\\":1\"}", "{\"live\":1"};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) assert(!report_live(&l, bad[i]));
}

/* Fifteen a second needs the next picture read while the last is sent. */
static void fast_live(void)
{
    static const char on[] = "{\"ok\":true,\"live\":1,\"live_fps\":15,\"live_h\":720,\"shot_interval\":0}";
    unsigned char *first, *second, *other;
    int w, h;
    start("{\"shot_interval\":0}", 200);
    watch(on);
    live = 0;
    at(10 * SEC);
    live_picture(10 * SEC, 720);
    settle(10 * SEC, 2, REPORTS_DELIVERED);
    live_picture(10 * SEC + SEC / 10, 720);
    live_hold = true;
    const uint64_t t = 10 * SEC + SEC / 5;
    unsigned ticket = 0;
    for (int i = 0; i < 1000 && !ticket; ++i) {
        at(t);
        ticket = reports_want_frame(&first, &w, &h);
    }
    assert(ticket && w == 1280 && h == 720);
    memset(first, 40, 1280 * 720 * 3);
    reports_finish_frame(ticket, true);
    wait_count(&live, 3);
    /* The server has not answered. The second picture uses the other buffer. */
    at(t + SEC / 30);
    no_ticket();
    at(t + SEC / 10);
    ticket = reports_want_frame(&second, &w, &h);
    assert(ticket && first != second);
    memset(second, 90, 1280 * 720 * 3);
    reports_finish_frame(ticket, true);
    /* It waits its turn, and there is no third. */
    at(t + SEC / 5);
    at(t + SEC / 4);
    assert(!reports_want_frame(&other, &w, &h) && live == 3);
    live_hold = false;
    for (int i = 0; i < 1000 && live < 4; ++i) at(t + SEC / 4);
    assert(live == 4);
    /* A waiting picture is dropped when the settings menu opens. */
    usleep(30000);
    live_hold = true;
    ticket = 0;
    for (int i = 0; i < 1000 && !ticket; ++i) {
        at(t + SEC / 2);
        ticket = reports_want_frame(&first, &w, &h);
    }
    assert(ticket);
    reports_finish_frame(ticket, true);
    wait_count(&live, 5);
    at(t + SEC);
    ticket = reports_want_frame(&second, &w, &h);
    assert(ticket && first != second);
    reports_finish_frame(ticket, true);
    tick(t + SEC, true, false, 2);
    live_hold = false;
    for (int i = 0; i < 30; ++i) at(t + SEC + 1);
    no_ticket();
    assert(live == 5);
    reports_shutdown();
    watching = "{\"ok\":true}";
}

static void damaged_identity(void)
{
    launch();
    FILE *f = fopen(id_path, "wb");
    assert(f && fputs("short", f) >= 0 && !fclose(f));
    ingests = 0;
    response = 200;
    at(0);
    settle(5 * SEC, 0, REPORTS_FAILED);
    at(10 * SEC);
    no_ticket();
    reports_shutdown();
    f = fopen(id_path, "rb");
    char buf[6] = {0};
    assert(f && fread(buf, 1, sizeof buf, f) == 5 && !strcmp(buf, "short") && !fclose(f));
    assert(!ingests);
}
#endif

int main(void)
{
    assert(mkdtemp(directory));
    reports_init(directory);
    tick(0, false, true, 2);
    tick(900 * SEC, false, true, 2);
    no_ticket();
    reports_shutdown();
    assert(reports_status() == REPORTS_OFF);
#ifdef GCF_HTTPS
    display = pthread_self();
    snprintf(id_path, sizeof id_path, "%s/report-id.bin", directory);
    snprintf(log_path, sizeof log_path, "%s/delivery.log", directory);
    snprintf(crash_path, sizeof crash_path, "%s/crash-report.pending", directory);
    assert(access(id_path, F_OK) && access(log_path, F_OK));
    defaults();
    cadence();
    failures();
    sessions();
    updates();
    notices_once();
    console();
    problems();
    cancellation();
    live_view();
    fast_live();
    damaged_identity();
    assert(!unlink(id_path) && !unlink(log_path));
#else
    reports_init(directory);
    tick(0, true, true, 2);
    tick(900 * SEC, true, true, 2);
    assert(reports_status() == REPORTS_OFFLINE && reports_update()->state == UPDATE_OFFLINE);
    no_ticket();
    reports_shutdown();
#endif
    assert(!rmdir(directory));
    puts("Report worker checks passed");
}
