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
    assert(!reports_want_frame(&p) && !reports_pending(0));
}

#ifdef GCF_HTTPS
#include "https_post.h"
#include "reports/wire.h"
#include <pthread.h>
#include <stdatomic.h>

static pthread_t display;
static char id_path[128], log_path[128], stable[65];
static atomic_uint ingests, images, cancelled;
static atomic_int response;
static _Atomic(const char *) controls;
enum { WAIT_FOR_CANCEL = -1 };

static void check_identity(void)
{
    FILE *f = fopen(id_path, "rb");
    unsigned char bytes[32];
    assert(f && fread(bytes, 1, sizeof bytes, f) == sizeof bytes);
    assert(fgetc(f) == EOF && !ferror(f) && !fclose(f));
    char ids[65] = {0};
    for (unsigned i = 0; i < sizeof bytes; ++i)
        snprintf(ids + i * 2, 3, "%02x", bytes[i]);
    if (!stable[0]) memcpy(stable, ids, sizeof ids);
    assert(!strcmp(ids, stable) && memcmp(ids, ids + 32, 32));
}

int https_post(const char *host, unsigned port, const char *path, const char *type,
               const void *data, size_t length, char *reply, size_t capacity, const _Atomic bool *cancel)
{
    assert(!pthread_equal(display, pthread_self()));
    assert(!strcmp(host, REPORT_DEFAULT_SERVER) && port == 443 && cancel);
    check_identity();
    const int code = response;
    const char *body = controls;
    char expected[256];
    if (!strcmp(path, "/api/v1/ingest")) {
        assert(!strcmp(type, "application/json") && length == strlen(data));
        snprintf(expected, sizeof expected, "{\"project\":\"" GCF_REPORT_PROJECT
                 "\",\"install\":\"%.32s\",\"session\":\"%.32s\",\"version\":\""
                 GCF_REPORT_VERSION "\",\"platform\":\"PS5\"", stable, stable + 32);
        assert(!strncmp(data, expected, strlen(expected)));
        assert(strstr(data, "\"state\":\"in game\",\"detail\":\"120 fps, 2160p, 2 pads\""));
        assert(strstr(data, "\"log\":\"boot=2 pc=0x80004000 fps=120 render=2160p pads=2\\n\"}"));
        if (!ingests) assert(strstr(data, "\"uptime\":5,"));
        ++ingests;
    } else {
        snprintf(expected, sizeof expected, "/api/v1/screenshot?project=" GCF_REPORT_PROJECT
                 "&install=%.32s&session=%.32s&width=480&height=270&format=rgb24", stable, stable + 32);
        assert(!strcmp(path, expected) && !strcmp(type, "application/octet-stream"));
        assert(length == 480 * 270 * 3);
        const unsigned char *rgb = data;
        for (size_t i = 0; i < length; ++i) assert(rgb[i] == (unsigned char)i);
        ++images;
    }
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

static void at(uint64_t now) { tick(now, true, true, 2); }

static void wait_count(atomic_uint *counter, unsigned n)
{
    for (int i = 0; i < 3000 && *counter < n; ++i) usleep(1000);
    assert(*counter == n);
}

static void settle(uint64_t now, unsigned reports, int status)
{
    for (int i = 0; i < 3000; ++i) {
        at(now);
        if (ingests == reports && reports_status() == status) return;
        usleep(1000);
    }
    fprintf(stderr, "At %llu us expected %u ingests and status %d, got %u and %d\n",
            (unsigned long long)now, reports, status, (unsigned)ingests, reports_status());
    abort();
}

static void start(const char *config, int code)
{
    reports_init(directory);
    assert(reports_status() == REPORTS_OFF);
    ingests = images = cancelled = 0;
    controls = config;
    response = code;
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
    assert(!reports_want_frame(NULL));
    unsigned ticket = reports_want_frame(&p);
    assert(ticket && p && reports_pending(ticket));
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

static void cancellation(void)
{
    reports_init(directory);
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

static void damaged_identity(void)
{
    reports_init(directory);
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
    assert(access(id_path, F_OK) && access(log_path, F_OK));
    defaults();
    cadence();
    failures();
    cancellation();
    damaged_identity();
    assert(!unlink(id_path) && !unlink(log_path));
#else
    reports_init(directory);
    tick(0, true, true, 2);
    tick(900 * SEC, true, true, 2);
    assert(reports_status() == REPORTS_OFFLINE);
    no_ticket();
    reports_shutdown();
#endif
    assert(!rmdir(directory));
    puts("Report worker checks passed");
}
