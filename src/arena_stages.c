/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "arena/stages.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t *stages[33];

int arena_stages_init(const char *data_dir)
{
    if (stages[2]) return 1;
    char path[576],magic[8];
    if (!data_dir || !*data_dir) return 0;
    int n=snprintf(path,sizeof path,"%s/" STAGE_CACHE,data_dir);
    if (n<0 || (size_t)n>=sizeof path) return 0;
    FILE *f=fopen(path,"rb");
    if (!f) return 0;
    size_t offsets[33],pixels=0;
    for (int i=2;i<=32;i++) {
        int w=stage_preview_width(i);
        offsets[i]=pixels;
        pixels+=(size_t)w*(w*9/16);
    }
    /* An incomplete transfer or a mismatched version must leave the
     * original menu intact. Never use file data to size allocations. */
    uint32_t *cache=NULL;
    if (fread(magic,1,8,f)==8 && !memcmp(magic,STAGE_MAGIC,8))
        cache=malloc(pixels*sizeof *cache);
    int ok=cache && fread(cache,sizeof *cache,pixels,f)==pixels && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) { free(cache); return 0; }
    for (int i=2;i<=32;i++) if (stage_preview_width(i)) stages[i]=cache+offsets[i];
    return 1;
}

const uint32_t *arena_stage_hd(int id,int *width,int *height)
{
    const uint32_t *ptr=(unsigned)id<33 ? stages[id] : NULL;
    int w=ptr ? stage_preview_width(id) : 0;
    if (width) *width=w;
    if (height) *height=w*9/16;
    return ptr;
}
