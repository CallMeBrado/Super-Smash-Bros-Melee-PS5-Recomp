// SPDX-License-Identifier: GPL-3.0-or-later
#include "arena/art.h"
#include "arena/stages.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc,char **argv)
{
    assert(argc==2);
    arena_art_init(argv[1]);
    char dir[]="build/check/cache-XXXXXX",path[120];
    assert(mkdtemp(dir));
    snprintf(path,sizeof path,"%s/" STAGE_CACHE,dir);
    int w,h;
    const uint32_t *base=arena_stage_image(28,&w,&h);
    assert(base && w==48 && h==48 && !arena_stages_init(dir));
    FILE *f=fopen(path,"wb");
    assert(f && fwrite(STAGE_MAGIC,1,8,f)==8 && !fclose(f));
    assert(!arena_stages_init(dir));
    assert(arena_stage_image(28,&w,&h)==base && w==48 && h==48);
    f=fopen(path,"ab");
    assert(f);
    uint32_t line[960];
    for (int i=2;i<=32;i++) {
        int size=stage_preview_width(i);
        if (!size) continue;
        for (int x=0;x<size;x++) line[x]=0xff000000u | ((unsigned)i<<16) | (unsigned)x;
        for (int y=0;y<size*9/16;y++) assert(fwrite(line,4,size,f)==(size_t)size);
    }
    assert(ftell(f)==33638408 && !fclose(f));
    assert(arena_stages_init(dir));
    assert(!arena_stage_hd(-1,&w,&h) && !w && !h);
    assert(!arena_stage_hd(33,NULL,NULL) && !arena_stage_hd(21,NULL,NULL) && !arena_stage_hd(26,NULL,NULL));
    for (int i=2;i<=32;i++) {
        int size=stage_preview_width(i);
        if (!size) continue;
        const uint32_t *pixels=arena_stage_hd(i,&w,&h);
        assert(pixels && w==size && h==size*9/16);
        assert(pixels[w*h-1]==(0xff000000u | ((unsigned)i<<16) | (unsigned)(w-1)));
    }
    assert(arena_stage_image(28,&w,&h)==arena_stage_hd(28,NULL,NULL) && w==960 && h==540);
    assert(!unlink(path) && !rmdir(dir));
    puts("Missing, truncated, complete and correctly indexed stage previews passed");
}
