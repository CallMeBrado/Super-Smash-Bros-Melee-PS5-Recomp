/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "arena/art.h"
#include "arena/stages.h"
#include <stdbool.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Only descriptor locations for GALE01 revision 2 are compiled into the
 * port. Both the image data and the palettes come from the installed disc. */
enum { FIGHTERS=26, STAGES=6, CHR_SIZE=0x3a2849, MAP_SIZE=0x9b78b };
typedef struct {
    uint32_t portraits[25][136*188],buttons[25][64*56],stocks[FIGHTERS][24*24];
    uint32_t stages[STAGES][64*56];
} Art;
static _Atomic(Art *) cache;

static const struct { int id,w,h; unsigned descriptor; } maps[STAGES]={
    {2,64,56,0x968f4}, {3,64,56,0x96924}, {8,64,56,0x968dc},
    {28,48,48,0x976f0}, {31,64,56,0x976c0}, {32,64,56,0x976d8}
};

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}

static uint32_t color(unsigned v,bool rgb565) {
    unsigned r,g,b,a=255;
    if (!rgb565 && v<0x8000) {
        a=(v>>12)*255/7;
        r=(v>>8&15)*17;
        g=(v>>4&15)*17;
        b=(v&15)*17;
    } else {
        r=(v>>(rgb565?11:10)&31)*255/31;
        g=rgb565 ? (v>>5&63)*255/63 : (v>>5&31)*255/31;
        b=(v&31)*255/31;
    }
    return a<<24 | r<<16 | g<<8 | b;
}

/* Each of these HSD textures has an adjacent palette. GX CI8 uses 8x4
 * pixel blocks and CI4 uses 8x8 blocks with the first pixel in the high
 * nibble. Dimensions come from the caller, never from untrusted data. */
static bool decode(const uint8_t *archive,unsigned desc,unsigned w,unsigned h,
                   bool ci4,bool rgb565,uint32_t *pixels) {
    const uint8_t *data=archive+32;
    unsigned end=be32(archive+4);
    if (end>be32(archive)-32 || desc+12>end ||
        be32(data+desc+4)!=(w<<16|h) || be32(data+desc+8)!=(ci4?8u:9u)) return false;
    unsigned offset=be32(data+desc);
    unsigned count=ci4?16:256, length=ci4?w*h/2:w*h;
    if (offset>end || end-offset<length+count*2+16) return false;
    const uint8_t *p=data+offset,*palette=p+length,*tlut=palette+count*2;
    if (be32(tlut)!=offset+length || be32(tlut+4)!=(rgb565?1u:2u) ||
        be32(tlut+12)>>16!=count) return false;
    uint32_t table[256];
    for (unsigned i=0;i<count;i++) table[i]=color(palette[2*i]*256u+palette[2*i+1],rgb565);
    const unsigned rows=ci4?8:4;
    for (unsigned y=0;y<h;y+=rows) for (unsigned x=0;x<w;x+=8)
        for (unsigned v=0;v<rows;v++) for (unsigned u=0;u<8;u++) {
            uint8_t index=ci4 ? (*p>>(u&1?0:4))&15 : *p;
            pixels[(y+v)*w+x+u]=table[index];
            if (!ci4 || u&1) ++p;
        }
    return true;
}

static bool load(FILE *f,uint8_t *buf,Art *out) {
    /* Character-select and stock tables use the external fighter order
     * except that Sheik is a transformation with her own stock at the end.
     * Small CSS buttons are separate objects in screen order. */
    static const unsigned button[25]={
        0x34d8a4,0x34d744,0x34da04,0x34e844,0x34de24,
        0x34d324,0x34e264,0x34d1a4,0x34d044,0x34e9c4,
        0x34e6c4,0x34db64,0x34d484,0x34e3c4,0x34dcc4,
        0x34e544,0x34df84,0x34d5e4,0x34e0e4,0x34ef64,
        0x34ee04,0x34f224,0x34eb44,0x34eca4,0x34f0c4
    };
    if (fread(buf,1,32,f)!=32 || memcmp(buf,"GALE01\0\2",8) || be32(buf+28)!=0xc2339f3d ||
        fseek(f,0x16196540,SEEK_SET) || fread(buf,1,CHR_SIZE,f)!=CHR_SIZE ||
        be32(buf)!=CHR_SIZE) return false; /* MnSlChr.usd */
    for (unsigned i=0;i<25;i++) {
        if (!decode(buf,0x361cec+24*i,136,188,false,false,out->portraits[i]) ||
            !decode(buf,button[i],64,56,false,false,out->buttons[i])) return false;
    }
    for (unsigned i=0;i<FIGHTERS;i++)
        if (!decode(buf,0x38d0bc+24*i,24,24,true,false,out->stocks[i])) return false;
    if (fseek(f,0x165df3a0,SEEK_SET) || fread(buf,1,MAP_SIZE,f)!=MAP_SIZE ||
        be32(buf)!=MAP_SIZE) return false; /* MnSlMap.usd */
    for (unsigned i=0;i<STAGES;i++)
        if (!decode(buf,maps[i].descriptor,maps[i].w,maps[i].h,false,true,out->stages[i])) return false;
    return true;
}

void arena_art_init(const char *iso_path) {
    if (!iso_path || atomic_load(&cache)) return;
    FILE *f=fopen(iso_path,"rb");
    if (!f) return;
    Art *out=malloc(sizeof *out),*empty=NULL;
    uint8_t *buf=malloc(CHR_SIZE);
    bool ok=out && buf && load(f,buf,out);
    free(buf);
    fclose(f);
    /* One title per process. Keep the decoded data immutable, never touch
     * the disc from a render callback, and allow retry after a failed load. */
    if (!ok || !atomic_compare_exchange_strong(&cache,&empty,out)) free(out);
}

static const uint32_t *image(const uint32_t *pixels,int width,int height,int *w,int *h) {
    if (w) *w=pixels?width:0;
    if (h) *h=pixels?height:0;
    return pixels;
}

static unsigned slot(unsigned id) {
    return id==19 ? 18 : id-(id>19);
}

const uint32_t *arena_portrait(int id,int *w,int *h) {
    const Art *a=atomic_load(&cache);
    return image(a && (unsigned)id<FIGHTERS?a->portraits[slot(id)]:NULL,136,188,w,h);
}

const uint32_t *arena_portrait_icon(int id,int *w,int *h) {
    const Art *a=atomic_load(&cache);
    return image(a && (unsigned)id<FIGHTERS?a->buttons[slot(id)]:NULL,64,56,w,h);
}

const uint32_t *arena_stock_icon(int id,int *w,int *h) {
    const Art *a=atomic_load(&cache);
    return image(a && (unsigned)id<FIGHTERS?a->stocks[id==19?25:slot(id)]:NULL,24,24,w,h);
}

const uint32_t *arena_stage_image(int id,int *w,int *h) {
    const Art *a=atomic_load(&cache);
    const uint32_t *hd=arena_stage_hd(id,w,h);
    if (hd) return hd;
    if (a) for (unsigned i=0;i<STAGES;i++) if (maps[i].id==id)
        return image(a->stages[i],maps[i].w,maps[i].h,w,h);
    return image(NULL,0,0,w,h);
}
