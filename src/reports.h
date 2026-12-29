/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    REPORTS_OFFLINE = -2,
    REPORTS_FAILED = -1,
    REPORTS_OFF = 0,
    REPORTS_PENDING = 1,
    REPORTS_DELIVERED = 2,
    REPORT_WIDTH = 480,
    REPORT_HEIGHT = 270,
    REPORT_LIVE_WIDTH = 1280,  /* Live View, or the size above when set to light */
    REPORT_LIVE_HEIGHT = 720
};

enum {
    UPDATE_OFF,                /* anonymous logs are off */
    UPDATE_OFFLINE,            /* built without the HTTPS transport */
    UPDATE_CHECKING,
    UPDATE_CURRENT,
    UPDATE_AVAILABLE,
    UPDATE_UNLISTED,           /* the server knows no release of this title */
    UPDATE_FAILED
};
typedef struct {
    int state;
    char latest[24], notes[2600]; /* set while CURRENT or AVAILABLE */
} ReportUpdate;

/* Call before the first tick and shut down before changing titles. Every
 * start after a shutdown is a new session under the same installation ID. */
void reports_init(const char *directory);
/* Display thread only. A shot is eligible only while the game is visible
 * and anonymous logs are on. No file or network waits. */
void reports_tick(bool enabled, bool shots, uint64_t now_us, unsigned fps,
                  unsigned height, unsigned pad_mask, uint32_t pc, int boot_status);
/* Before each tick: the game's own frame counter, the frame rate it should
 * have now (0 not to judge it) and where the player is, such as a course. The
 * text is a fixed name and never anything the player typed. */
void reports_game(unsigned frames, unsigned target, const char *stage);
/* Display thread only. A fixed message about something that went wrong. */
void reports_problem(const char *message);
/* Any thread. Save a crash report for the next start, as the game is about to
 * end. Nothing is written while anonymous logs are off. */
void reports_fatal(const char *message);
int reports_status(void);
/* The newest release. Checked every 30 minutes while anonymous logs are on. */
const ReportUpdate *reports_update(void);
/* The player asked. Checks on the next tick, at most once in ten seconds. */
void reports_check_update(void);
/* Take a notice received since the last call. Each one is returned once. */
bool reports_notice(char *out, size_t size);
/* At most one ticket, for a screenshot or, only while the maintainer watches
 * this session, a Live View picture. Either size above can be asked for.
 * Write top-down RGB24 pixels of that size before returning the
 * ticket. The buffer remains owned by the worker after a successful handoff. */
unsigned reports_want_frame(unsigned char **rgb, int *width, int *height);
bool reports_pending(unsigned ticket);
void reports_finish_frame(unsigned ticket, bool success);
void reports_shutdown(void);
