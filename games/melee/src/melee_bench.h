/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <unistd.h>
#include "arena/arena.h"
extern uint64_t melee_scene(void);
extern void melee_test_stage(unsigned);
/* Local development harness. Opt in for one launch only with benchmark.once.
 * First line is a duration in seconds, then optional "first_GX last_GX mask [lx ly]"
 * rows. A physical button cancels scripted input for the rest of this run. */
static struct {
    uint64_t start, end, window, last_frame;
    unsigned gx, vi, added, eligible, count, gaps[256], swaps, worst_swap;
    unsigned draw, slow, frames, events, read_pending, captured;
    struct { unsigned first,last,buttons,lx,ly; } event[32];
    int active, scripted;
} bench;

extern unsigned melee_eligible(void);

static int arena_mode,arena_phase,arena_page=-1;
static uint64_t arena_next;
int melee_test_online(void) { return arena_mode; }

static void benchmark_start(int enabled)
{
    if (!enabled) return;
    FILE *f=fopen(DATA_DIR "/benchmark.once","r");
    if (!f) return;
    unsigned duration=0;
    char line[96];
    if (fgets(line,sizeof line,f) && sscanf(line,"%u",&duration)==1 && duration>=5 && duration<=300) {
        for (unsigned i=0;i<32 && fgets(line,sizeof line,f);i++) {
            unsigned a,b,buttons,x=128,y=128;
            char extra;
            int fields=sscanf(line,"%u%u%x%u%u %c",&a,&b,&buttons,&x,&y,&extra);
            if ((fields!=3 && fields!=5) || !a || a>b || b-a>120 || buttons>65535 ||
                x>255 || y>255 || (i && a<=bench.event[i-1].last)) {
                bench.events=0;
                break;
            }
            bench.event[i].lx=x;
            bench.event[i].ly=y;
            bench.event[i].first=a;
            bench.event[i].last=b;
            bench.event[i].buttons=buttons;
            bench.events++;
        }
    }
    fclose(f);
    if (unlink(DATA_DIR "/benchmark.once") || duration<5 || duration>300) return;
    f=fopen(DATA_DIR "/perf.csv","w");
    if (!f) return;
    fprintf(f,"elapsed_us,window_us,gx,vi,output,last_frame,p50_us,p95_us,p99_us,max_us,over25,max_draw_us,max_swap_us,capture,major,minor,match_frame,midpoints,eligible\n");
    fclose(f);
    f=fopen(DATA_DIR "/stage.once","r");
    if (f) {
        unsigned stage=0;
        int ok=fscanf(f,"%u",&stage);
        fclose(f);
        if (!unlink(DATA_DIR "/stage.once") && ok==1 && stage>=2 && stage<=32)
            melee_test_stage(stage);
    }
    bench.window=bench.start=time_us();
    bench.end=bench.start+duration*1000000ULL;
    bench.active=1;
    bench.scripted=bench.events>0;
    f=fopen(DATA_DIR "/arena.once","r");
    if (f) {
        int size=0;
        int ok=fscanf(f,"%d",&size);
        fclose(f);
        if (!unlink(DATA_DIR "/arena.once") && ok==1 && (size==2 || size==4)) {
            arena_mode=size;
            bench.scripted=1;
            unlink(DATA_DIR "/arena-test.log");
        }
    }
}

static int benchmark_pad(AppPad *pad,uint64_t now)
{
    if (!bench.active || !bench.scripted) return 0;
    if (pad->buttons || pad->lx<88 || pad->lx>168 || pad->ly<88 || pad->ly>168) {
        if (pad->connected) { bench.scripted=0; return 0; }
    }
    if (!pad->connected) *pad=(AppPad){0,128,128,128,128,0,0,1};
    unsigned n=guest_presented();
    if (arena_mode) {
        ArenaView v;
        arena_snapshot(&v);
        if (arena_page!=v.screen) {
            FILE *f=fopen(DATA_DIR "/arena-test.log","a");
            if (f) {
                fprintf(f,"page=%d code=%s count=%d stage=%d xp=%u wins=%u losses=%u %s\n",
                        v.screen,v.code,v.count,v.stage,v.stats.xp,v.stats.wins,v.stats.losses,v.notice);
                fclose(f);
            }
            arena_page=v.screen;
        }
        if (v.screen==ARENA_PLAY) {
            pad->lx=255;
            return 1;
        }
        if (now>=arena_next) {
            if (!arena_phase && n>200 && v.available) {pad->buttons=0x1000;arena_phase=1;}
            else if (arena_phase==1 && v.screen==ARENA_HOME && v.connected) {
                if (arena_mode==4 && !v.cursor) pad->buttons=64;
                else {pad->buttons=0x8000;arena_phase=2;}
            } else if (arena_phase==2 && v.screen==ARENA_PICK) {pad->buttons=0x4000;arena_phase=3;}
            else if (arena_phase==3 && v.screen==ARENA_LOBBY) {
                int stage=0;
                for (int j=0;j<4;j++) if (v.stages[j]==31 || v.stages[j]==32) stage=j;
                if (v.cursor!=stage) pad->buttons=32;
                else {pad->buttons=0x4000;arena_phase=4;}
            }
            arena_next=now+250000;
        }
        return 1;
    }
    for (unsigned i=0;i<bench.events;i++)
        if (n>=bench.event[i].first && n<=bench.event[i].last) {
            pad->buttons=bench.event[i].buttons;
            pad->lx=(uint8_t)bench.event[i].lx;
            pad->ly=(uint8_t)bench.event[i].ly;
        }
    return 1;
}

static int benchmark_compare(const void *a,const void *b)
{
    unsigned x=*(const unsigned*)a,y=*(const unsigned*)b;
    return (x>y)-(x<y);
}

static unsigned benchmark_quantile(unsigned percent)
{
    return bench.count ? bench.gaps[(bench.count*percent+99)/100-1] : 0;
}

static void benchmark_frame(uint64_t before,uint64_t rendered,uint64_t swapped)
{
    if (!bench.active) return;
    unsigned n=guest_presented();
    unsigned added=guest_midpoints(), eligible=melee_eligible();
    if (n+added!=bench.frames) {
        if (bench.last_frame && bench.count<256) {
            unsigned dt=(unsigned)(swapped-bench.last_frame);
            bench.gaps[bench.count++]=dt;
            if (dt>25000) bench.slow++;
        }
        bench.last_frame=swapped;
        bench.frames=n+added;
    }
    bench.swaps++;
    if (rendered-before>bench.draw) bench.draw=(unsigned)(rendered-before);
    if (swapped-rendered>bench.worst_swap) bench.worst_swap=(unsigned)(swapped-rendered);
    if (swapped-bench.window<1000000 && swapped<bench.end) return;
    unsigned vi=guest_retraces();
    qsort(bench.gaps,bench.count,sizeof(unsigned),benchmark_compare);
    FILE *f=fopen(DATA_DIR "/perf.csv","a");
    if (f) {
        uint64_t state=melee_scene();
        fprintf(f,"%llu,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%02x,%02x,%u,%u,%u\n",
                (unsigned long long)(swapped-bench.start),(unsigned long long)(swapped-bench.window),
                n-bench.gx,vi-bench.vi,bench.swaps,n,benchmark_quantile(50),benchmark_quantile(95),
                benchmark_quantile(99),benchmark_quantile(100),bench.slow,bench.draw,bench.worst_swap,bench.captured,
                (unsigned)(state>>40),(unsigned)(state>>32)&255,(unsigned)state,
                added-bench.added,eligible-bench.eligible);
        fclose(f);
    }
    bench.window=swapped;
    bench.vi=vi;
    bench.gx=n;
    bench.added=added;
    bench.eligible=eligible;
    bench.count=bench.slow=bench.swaps=bench.draw=bench.worst_swap=bench.captured=0;
    if (swapped>=bench.end) {
        bench.active=0;
        if (bench.read_pending==2) gl_display_cancel_game();
    } else if (!bench.read_pending && !unlink(DATA_DIR "/capture.once")) {
        bench.read_pending=1;
    }
}

/* Only a manual marker during an offline benchmark can request a frame.
 * Exclude its window from timing analysis. The PS5 never sends it anywhere. */
static void benchmark_readback(void)
{
    static unsigned char rgb[480*270*3];
    if (!bench.active || !bench.read_pending) return;
    bench.captured=1;
    if (bench.read_pending==1) {
        if (gl_display_request_game(480,270)) bench.read_pending=2;
        return;
    }
    int ready=gl_display_take_game(rgb,480,270);
    if (!ready) return;
    bench.read_pending=0;
    if (ready<0) return;
    FILE *f=fopen(DATA_DIR "/capture.tmp","wb");
    if (!f) return;
    int ok=fprintf(f,"P6\n480 270\n255\n")>0 && fwrite(rgb,1,sizeof rgb,f)==sizeof rgb;
    if (fclose(f)==0 && ok) rename(DATA_DIR "/capture.tmp",DATA_DIR "/capture.ppm");
}
