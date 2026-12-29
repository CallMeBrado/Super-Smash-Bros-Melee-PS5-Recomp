/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "app.h"
#include "tuning.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Boot once per process. Return 1 with audio, 0 for silent, negative on error. */
enum { GUEST_SAVE_FAILED = -2 };
int guest_boot(const char *image, const char *data_dir, int height, int widescreen, int32_t user);
unsigned guest_texture_pack(const char *data_dir, int enabled);
unsigned guest_retraces(void);
unsigned guest_presented(void);
/* For the anonymous reports, on the display thread. Write a fixed name for
 * where the player is, such as a course, or leave it empty. Return the frame
 * rate the game should have now, or 0 where it is not judged. A title can
 * define this in games/<slug>/src. */
unsigned guest_context(char *stage, size_t size);
unsigned guest_midpoints(void);
unsigned guest_peak(void);
/* Direct samples go through the runtime's synchronized SI channel API. */
void guest_set_pads(const AppPad pads[4]);
/* Return the highest supported OpenGL anisotropy factor, or 1 for none. */
int guest_options(int volume,int dead_zone,int sensitivity,int widescreen,int anisotropy);
void guest_tuning(const Tuning *settings);
#ifdef __PROSPERO__
/* Called on the UI thread only after a successful boot. */
int ps5_capture_pad(int captured);
#endif
/* NULL pads means that a platform poller is the sole input writer.
   Returns the layout of the frame displayed, including repeat frames. */
FrameLayout guest_update(const AppPad pads[4], uint32_t *pixels, int stride, int aa, int sharpness);
void guest_shutdown(void);
#ifdef __cplusplus
}
#endif
