/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    REPORTS_OFFLINE = -2,
    REPORTS_FAILED = -1,
    REPORTS_OFF = 0,
    REPORTS_PENDING = 1,
    REPORTS_DELIVERED = 2,
    REPORT_WIDTH = 480,
    REPORT_HEIGHT = 270
};

/* Call before the first tick and shut down before changing titles. Every
 * start after a shutdown is a new session under the same installation ID. */
void reports_init(const char *directory);
/* Display thread only. A shot is eligible only while the game is visible
 * and anonymous logs are on. No file or network waits. */
void reports_tick(bool enabled, bool shots, uint64_t now_us, unsigned fps,
                  unsigned height, unsigned pad_mask, uint32_t pc, int boot_status);
int reports_status(void);
/* At most one ticket. Write top-down RGB24 pixels before returning the
 * ticket. The buffer remains owned by the worker after a successful handoff. */
unsigned reports_want_frame(unsigned char **rgb);
bool reports_pending(unsigned ticket);
void reports_finish_frame(unsigned ticket, bool success);
void reports_shutdown(void);
