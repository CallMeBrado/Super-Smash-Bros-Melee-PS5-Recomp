// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include "picture.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The display thread owns the context for its entire lifetime. */
int gl_display_init(int height, int cap, void (*record)(const char *,int));
int gl_display_active(void);
/* Immutable images that will only be sampled. Never use for EFBs or
   other framebuffer attachments. Returns zero without texture storage. */
int gl_display_sample_storage(int levels,int width,int height,int bc7);
int gl_display_refresh(void);
void gl_display_picture(Picture picture);
void gl_display_game(unsigned texture, int widescreen, int aa, int sharpness);
void gl_display_game_region(unsigned texture, int widescreen, int aa, int sharpness, float visible_height);
/* Badge corners use zero alpha to preserve the original game underneath. */
void gl_display_badge(const uint32_t *pixels, int x, int y, int w, int h);
void gl_display_overlay(const uint32_t *pixels, int x, int y, int w, int h);
int gl_display_swap(const uint32_t *pixels);
void gl_display_shutdown(void);
/* One game-only frame of 480x270 or 1280x720, display thread only. Request
 * between gl_display_game and swap (1 queued, 0 rejected). Take writes
 * width*height*3 top-down RGB bytes and returns 1 on success, 0 if still
 * pending or -1 on failure. A large frame is copied over several calls,
 * always into the same buffer. Cancel drops the pending frame and frees its storage. */
int gl_display_request_game(int width,int height);
int gl_display_take_game(unsigned char *rgb,int width,int height);
void gl_display_cancel_game(void);
#ifdef __cplusplus
}
#endif
