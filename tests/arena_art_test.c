// SPDX-License-Identifier: GPL-3.0-or-later
// Run against a locally provided GALE01 rev 2 disc. No files are extracted.
#include "arena/art.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef const uint32_t *(*Lookup)(int,int *,int *);

static void missing(Lookup lookup,int id) {
    int w=1,h=1;
    assert(!lookup(id,&w,&h) && !w && !h);
}

static const uint32_t *expect(Lookup lookup,int id,int width,int height) {
    int w=0,h=0;
    const uint32_t *p=lookup(id,&w,&h);
    assert(p && w==width && h==height && p==lookup(id,NULL,NULL));
    int opaque=0,transparent=0;
    for (int j=0;j<w*h;j++) {
        opaque+=(p[j]>>24)==255;
        transparent+=(p[j]>>24)==0;
    }
    assert(opaque>0);
    if (lookup==arena_stage_image) assert(opaque==w*h);
    if (lookup==arena_portrait || lookup==arena_stock_icon) assert(transparent>0);
    return p;
}

int main(int argc,char **argv) {
    assert(argc==2);
    arena_art_init(NULL);
    arena_art_init(argv[0]); /* Unrelated file, wrong disc header. */
    missing(arena_portrait,0);
    missing(arena_stage_image,2);
    arena_art_init(argv[1]);
    for (int i=0;i<26;i++) {
        const uint32_t *portrait=expect(arena_portrait,i,136,188);
        const uint32_t *button=expect(arena_portrait_icon,i,64,56);
        const uint32_t *stock=expect(arena_stock_icon,i,24,24);
        for (int j=0;j<i;j++) {
            // Sheik has her own stock, but shares Zelda's character-select art.
            int same=i==19 && j==18;
            assert((portrait==arena_portrait(j,NULL,NULL))==same);
            assert((button==arena_portrait_icon(j,NULL,NULL))==same);
            assert(memcmp(stock,arena_stock_icon(j,NULL,NULL),24*24*sizeof *stock));
        }
    }
    const int ids[]={2,3,8,28,31,32};
    for (int i=0;i<6;i++) {
        int small=ids[i]==28;
        expect(arena_stage_image,ids[i],small?48:64,small?48:56);
    }
    missing(arena_stage_image,0);
    missing(arena_portrait,-1);
    missing(arena_portrait_icon,26);
    missing(arena_stock_icon,26);
    puts("Melee disc portraits, stock icons, stage previews and fallback checks passed");
}
