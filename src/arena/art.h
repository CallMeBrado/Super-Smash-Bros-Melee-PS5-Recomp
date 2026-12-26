/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Read once from a locally mounted GALE01 rev 2 ISO. The returned images
 * are immutable row-major 0xAARRGGBB with straight alpha. All lookups return
 * NULL with zero dimensions while unavailable or for an unknown ID. */
void arena_art_init(const char *iso_path);
const uint32_t *arena_portrait(int fighter,int *w,int *h);
const uint32_t *arena_portrait_icon(int fighter,int *w,int *h);
const uint32_t *arena_stock_icon(int fighter,int *w,int *h);
const uint32_t *arena_stage_image(int stage,int *w,int *h);
#ifdef __cplusplus
}
#endif
