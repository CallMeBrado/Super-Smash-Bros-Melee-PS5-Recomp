/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Wire format compatible with CallMeBrado/Pokopia-PS5-Recomp,
 * gfx-bridge/telemetry.c. Kept independent of the socket implementation. */
#pragma once
#include "console.h"
#include "diagnostics.h"
#include "game_config.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define REPORT_DEFAULT_SERVER "logs.callmebrado.xyz"

/* The update check names the game and its version, and carries no IDs. */
#define REPORT_RELEASE "{\"project\":\"" GCF_REPORT_PROJECT "\",\"version\":\"" GCF_REPORT_VERSION "\"}"

typedef struct {
    unsigned uptime, fps, render_height, pad_mask;
    uint32_t pc;
    int boot_status;
    bool crashed;
    ReportDiagnostics diag;
} ReportSample;
/* Enough for the longest report. */
enum { REPORT_BODY = 2048 };

static inline void report_ids(char ids[64], const uint8_t tokens[32])
{
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 32; ++i) {
        ids[2 * i] = hex[tokens[i] >> 4];
        ids[2 * i + 1] = hex[tokens[i] & 15];
    }
}

/* A report contains only the fixed fields below, the console model and
 * firmware, the diagnostics and two random tokens. The log is made here from
 * those values. No log file is read. */
static inline size_t report_json(char *dst, size_t cap, const ReportSample *sample,
                                 const uint8_t tokens[32], const ReportConsole *console)
{
    char ids[64], diag[512];
    const ReportSample s = *sample;
    report_ids(ids, tokens);
    if (!report_diagnostics(diag, sizeof diag, &s.diag)) return 0;
    unsigned pads = 0;
    for (unsigned i = 0; i < 4; ++i) pads += (s.pad_mask >> i) & 1;
    int n = snprintf(dst, cap,
        "{\"project\":\"" GCF_REPORT_PROJECT "\",\"install\":\"%.32s\",\"session\":\"%.32s\","
        "\"version\":\"" GCF_REPORT_VERSION "\",\"platform\":\"PS5\",\"firmware\":\"%s\","
        "\"hardware\":\"%s\",\"state\":\"%s\",\"detail\":\"%u fps, %up, %u pads\","
        "\"uptime\":%u,\"diag\":%s,\"log\":\"%sboot=%d pc=0x%08x fps=%u render=%up pads=%u\\n\"}",
        ids, ids + 32, console->firmware, console->hardware,
        s.crashed ? "crashed" : s.boot_status < 0 ? "stopped" : s.boot_status == 2 ? "in game" : "loading", s.fps,
        s.render_height, pads, s.uptime, diag, s.diag.alerts, s.boot_status, (unsigned)s.pc,
        s.fps, s.render_height, pads);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
