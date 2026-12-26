/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

/* Private local preview cache. RGB data never belongs in a title package.
 * Stages are stored by ascending external ID in top-down BGRA order. */
#define STAGE_CACHE "stage-previews-v1.bgra"
#define STAGE_MAGIC "GALE01\x02\x01"
static inline int stage_preview_width(int id)
{
    if (id<2 || id>32 || id==21 || id==26) return 0;
    return id==2 || id==3 || id==8 || id==28 || id>=31 ? 960 : 640;
}

#ifdef __cplusplus
extern "C" {
#endif
/* Call once on the app thread before starting the guest. */
int arena_stages_init(const char *data_dir);
const uint32_t *arena_stage_hd(int stage_id,int *width,int *height);
#ifdef __cplusplus
}
#endif
