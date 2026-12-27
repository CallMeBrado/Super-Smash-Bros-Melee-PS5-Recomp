/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <unistd.h>
#include "arena/arena.h"
extern uint64_t melee_scene(void);
extern unsigned melee_sudden_checks(void);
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

static int arena_mode,arena_phase,arena_page=-1,arena_sudden;
static uint64_t arena_next;
int melee_test_online(void) { return arena_mode; }
int melee_test_sudden(void) { return arena_sudden; }

/* Opt in with arena-ui.once alongside the two benchmark markers. Only
 * scripted private rooms use this path. Save the opaque menu canvas, never
 * GPU readback or system UI. Each local BGRA file covers FRAME_W x FRAME_H. */
enum MenuShot { SHOT_NONE, SHOT_HOME, SHOT_PICK, SHOT_LOBBY, SHOT_FULL, SHOT_RESULT };
static struct {
    int enabled;
    unsigned saved;
    enum MenuShot page,pending;
    uint64_t settle;
} menu_capture;

static enum MenuShot benchmark_menu_page(const ArenaView *v)
{
    if (!v->connected || strcmp(v->name,"ConsoleTest")) return SHOT_NONE;
    if (v->screen==ARENA_HOME) return SHOT_HOME;
    if (v->screen==ARENA_PICK) return SHOT_PICK;
    if (v->action!=1 || strlen(v->code)!=6) return SHOT_NONE;
    if (v->screen==ARENA_LOBBY) return v->count==v->mode ? SHOT_FULL : SHOT_LOBBY;
    if (v->screen==ARENA_RESULT) return SHOT_RESULT;
    return SHOT_NONE;
}

static int benchmark_menu_wait(const ArenaView *v,uint64_t now)
{
    enum MenuShot page=benchmark_menu_page(v);
    if (menu_capture.page!=page) {
        menu_capture.page=page;
        menu_capture.settle=now+400000;
    }
    if (page && !(menu_capture.saved & (1u<<page))) {
        if (now>=menu_capture.settle) menu_capture.pending=page;
        return 1;
    }
    /* Hold the host's vote until every seat is visible. */
    return page==SHOT_LOBBY;
}

static void benchmark_menu_save(const uint32_t *pixels)
{
    static const char *const names[]={"","home","pick","lobby","full","result"};
    enum MenuShot page=menu_capture.pending;
    if (!page) return;
    menu_capture.pending=SHOT_NONE;
    ArenaView v;
    arena_snapshot(&v);
    if (benchmark_menu_page(&v)!=page) return;
    menu_capture.saved|=1u<<page;
    bench.captured=1;
    char dest[sizeof DATA_DIR + 32];
    snprintf(dest,sizeof dest,DATA_DIR "/arena-ui-%s.bgra",names[page]);
    const char *tmp=DATA_DIR "/arena-ui.tmp";
    FILE *out=fopen(tmp,"wb");
    if (!out) return;
    size_t count=FRAME_W*FRAME_H;
    int ok=fwrite(pixels,sizeof *pixels,count,out)==count;
    if (fclose(out) || !ok || rename(tmp,dest)) unlink(tmp);
}

/* arena-victory.once is a separate local opt-in for the private script.
 * The only source of pixels is the uncomposited GX image. A room code is
 * compared in memory only. The trace contains neither names nor codes. */
/* Capture phases can share a scene, since a tie ends in TIME! and
 * the decisive GAME! can also be in the Sudden Death scene. */
enum { CAP_END=2, CAP_SUDDEN=3, CAP_POSE=4, CAP_TIE=5 };
static const struct { int phase; unsigned ms; const char *path; } victory_frames[]={
    {CAP_END,     300, DATA_DIR "/arena-victory-game.ppm"},
    {CAP_END,    1100, DATA_DIR "/arena-victory-finish.ppm"},
    {CAP_POSE,    450, DATA_DIR "/arena-victory-pose1.ppm"},
    {CAP_POSE,   1400, DATA_DIR "/arena-victory-pose2.ppm"},
    {CAP_POSE,   3100, DATA_DIR "/arena-victory-result.ppm"},
    {CAP_TIE,     400, DATA_DIR "/arena-victory-time.ppm"},
    {CAP_SUDDEN,  300, DATA_DIR "/arena-victory-sudden.ppm"},
    {CAP_SUDDEN, 1100, DATA_DIR "/arena-victory-play.ppm"}
};
static struct {
    int enabled,scene,stay;
    uint64_t entered;
    unsigned requested;
    const char *pending;
    char room[8],last[192];
} victory;

static void benchmark_victory_start(void)
{
    FILE *f=fopen(DATA_DIR "/arena-victory.once","r");
    if (!f) return;
    victory.stay=fgetc(f)=='W'; // reverse test, virtual opponents walk off
    fclose(f);
    if (unlink(DATA_DIR "/arena-victory.once")) return;
    victory.enabled=1;
    arena_sudden=!unlink(DATA_DIR "/arena-sudden.once");
    unlink(DATA_DIR "/arena-victory.log");
    for (unsigned i=0;i<sizeof victory_frames/sizeof victory_frames[0];i++)
        unlink(victory_frames[i].path);
}

static void benchmark_victory(const ArenaView *v,uint64_t now)
{
    if (v->action!=1 || strcmp(v->name,"ConsoleTest") || strlen(v->code)!=6) return;
    if (!victory.room[0]) memcpy(victory.room,v->code,sizeof victory.room);
    int same=!strcmp(victory.room,v->code);
    uint64_t scene=melee_scene();
    unsigned major=scene>>40,minor=(scene>>32)&255;
    int phase=0;
    if (major==2) {
        if (minor==4 && v->native==2) phase=CAP_POSE;
        else if ((minor==2 || minor==3) && v->native==1) phase=CAP_END;
        else if (arena_sudden && minor==2 && v->native==3) phase=CAP_TIE;
        else if (arena_sudden && minor==3 && v->sudden && v->screen==ARENA_PLAY) phase=CAP_SUDDEN;
    }
    if (victory.scene!=phase) {
        victory.scene=phase;
        victory.entered=now;
    }

    unsigned seats=0,votes=0;
    for (int i=0;i<4;i++) if (v->seats[i].name[0]) {
        seats|=1u<<i;
        if (v->seats[i].vote>=0) votes|=1u<<i;
    }
    char state[sizeof victory.last];
    snprintf(state,sizeof state,"scene=%02x/%02x page=%d native=%d same=%d count=%d/%d seats=%x votes=%x "
             "stage=%d winner=%d xp=%u wins=%u losses=%u sudden=%d at300=%x",
             major,minor,v->screen,v->native,same,v->count,v->mode,seats,votes,v->stage,
             v->winner,v->stats.xp,v->stats.wins,v->stats.losses,v->sudden,melee_sudden_checks());
    if (strcmp(state,victory.last)) {
        strcpy(victory.last,state);
        FILE *out=fopen(DATA_DIR "/arena-victory.log","a");
        if (out) {
            fprintf(out,"ms=%llu gx=%u tick=%u %s\n",(unsigned long long)((now-bench.start)/1000),
                    guest_presented(),(unsigned)scene,state);
            fclose(out);
        }
    }

    if (!same || !phase || !v->connected || bench.read_pending) return;
    for (unsigned i=0;i<sizeof victory_frames/sizeof victory_frames[0];i++) {
        if (phase!=victory_frames[i].phase || (victory.requested&(1u<<i)) ||
            now-victory.entered<victory_frames[i].ms*1000u) continue;
        if (gl_display_request_game(480,270)) {
            victory.requested|=1u<<i;
            victory.pending=victory_frames[i].path;
            bench.read_pending=2;
            bench.captured=1;
        }
        return;
    }
}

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
            benchmark_victory_start();
            menu_capture.enabled=!unlink(DATA_DIR "/arena-ui.once");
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
        if (menu_capture.enabled && benchmark_menu_wait(&v,now)) return 1;
        if (v.native) return 1; /* Never skip or steer the victory scene. */
        if (v.screen==ARENA_PLAY) {
            /* Let regulation expire tied. Only the extra round gets
             * scripted directional input. No writes to guest gameplay. */
            pad->lx=arena_sudden ? (v.sudden ? 255:128) : (victory.stay ? 128:255);
            return 1;
        }
        if (now>=arena_next) {
            if (!arena_phase && n>140) {
                // Use the same path as a player. Skip the opening movie,
                // press Start on the title, then Triangle at the root.
                unsigned major=(unsigned)(melee_scene()>>40);
                if (v.available) {pad->buttons=0x1000;arena_phase=1;}
                else if (major==0x18 || major==0) pad->buttons=8;
            }
            else if (arena_phase==1 && v.screen==ARENA_HOME && v.connected) {
                if (arena_mode==4 && !v.cursor) pad->buttons=64;
                else {pad->buttons=0x8000;arena_phase=2;}
            } else if (arena_phase==2 && v.screen==ARENA_PICK) {pad->buttons=0x4000;arena_phase=3;}
            else if (arena_phase==3 && v.screen==ARENA_LOBBY) {
                int stage=0;
                static const int preference[]={8,2,3,28,31,32};
                for (unsigned k=0;k<sizeof preference/sizeof preference[0];k++)
                    for (int j=0;j<4;j++) if (v.stages[j]==preference[k]) stage=j;
                if (v.cursor!=stage) pad->buttons=((v.cursor^stage)&2) ? 64 : 32;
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

/* Capture windows are excluded from timing analysis. Files stay local. */
static void benchmark_readback(void)
{
    static unsigned char rgb[480*270*3];
    if (!bench.active) return;
    if (victory.enabled && bench.scripted) {
        ArenaView v;
        arena_snapshot(&v);
        unsigned pending=bench.read_pending;
        benchmark_victory(&v,time_us());
        if (!pending) return;
    }
    if (!bench.read_pending) return;
    bench.captured=1;
    if (bench.read_pending==1) {
        if (gl_display_request_game(480,270)) bench.read_pending=2;
        return;
    }
    int ready=gl_display_take_game(rgb,480,270);
    if (!ready) return;
    bench.read_pending=0;
    const char *path=victory.pending;
    victory.pending=NULL;
    if (ready<0 || (path && !bench.scripted)) return;
    FILE *f=fopen(DATA_DIR "/capture.tmp","wb");
    if (!f) return;
    int ok=fprintf(f,"P6\n480 270\n255\n")>0 && fwrite(rgb,1,sizeof rgb,f)==sizeof rgb;
    if (fclose(f) || !ok || rename(DATA_DIR "/capture.tmp",path ? path : DATA_DIR "/capture.ppm"))
        unlink(DATA_DIR "/capture.tmp");
}
