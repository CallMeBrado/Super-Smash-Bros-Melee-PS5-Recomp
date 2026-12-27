/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "app.h"
#include "picture.h"
#include "reports.h"
#include "tuning.h"

typedef struct {
    int open, render_height, target_fps, show_fps, show_debug;
    int widescreen, interpolation, anti_aliasing, sharpness;
    int anonymous_logs, report_status;
    int tab, row, save_failed, wait_release;
    uint32_t previous;
    uint64_t touch_start_us, repeat_us;
    const char *ini_path;
    int hd_textures, pack_installed, pack_active, pack_changed, upload_pack;
    Picture picture;
    int anisotropy, volume, dead_zone, sensitivity;
    int max_anisotropy, stick_x, stick_y;
    Tuning tune;
    int binding, listen;
    int notifications;
    char notice[128];          /* shown while not empty */
    const ReportUpdate *update; /* NULL until the app has one */
    int updates_page, scroll, check_update;
} Ui;

typedef struct {
    float fps, sim_hz, gx_fps, generated_fps;
    unsigned pad_mask, display_hz, audio_peak;
    int active_height, audio_active, wide_frame;
} UiStats;

typedef struct { int x,y,w,h; } UiRect;
typedef struct { UiRect rects[5]; int count,cutout; } UiPanels;

#ifdef __cplusplus
extern "C" {
#endif
/* ini_path must live as long as ui. Pass NULL for memory-only settings. */
void ui_init(Ui *ui, const char *ini_path);
void ui_pack_installed(Ui *ui);
/* Supply raw DualSense bits. A nonzero result reserves P1 for the UI. */
int ui_input(Ui *ui, uint32_t buttons, uint64_t now_us);
/* Draw into a 1920x1080 BGRA canvas. The platform blits opaque panels. */
UiPanels ui_draw(const Ui *ui, uint32_t *pixels, int stride, const UiStats *stats);
void ui_label(uint32_t *pixels, int stride, int x, int baseline, int size,
              uint32_t color, const char *text);
int ui_label_width(int size, const char *text);
void ui_text(uint32_t *pixels, int stride, int x, int y, int scale,
             uint32_t color, const char *text);
#ifdef __cplusplus
}
#endif
