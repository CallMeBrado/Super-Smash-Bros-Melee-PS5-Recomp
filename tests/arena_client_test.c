// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the real menu, input queue and worker without contacting a relay.
#include "arena/arena.h"
#include "arena/roster.h"
#include "arena/net.h"
#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char pending[512], last_key[65];
static unsigned sessions,rounds;
static uint32_t pixels[1920*1080];

void *arena_open(void) { return pending; }
void arena_close(void *ws) { assert(ws==pending); }
void arena_cancel(bool stop) { (void)stop; }
bool arena_write(void *ws,const char *msg) {
    assert(ws==pending && !*pending);
    if (!strncmp(msg,"HELLO 2 ",8)) {
        assert(strlen(msg)>73 && msg[72]==' ');
        if (sessions++) assert(!memcmp(last_key,msg+8,64));
        memcpy(last_key,msg+8,64);
        strcpy(pending,"ME 4 190 6 2 7 3 3 5 0 0");
    } else if (!strcmp(msg,"PLAY 4 11 000000")) {
        strcpy(pending,"ROOM 4 000000 2 12 2 31 8 32 4 0 41 0 1 0 0 0 1 42 1 3 5 3 2"
                       " 2 436c69656e74 11 2 6 2 -1 3 44 5 2 2 3 0");
    } else if (!strcmp(msg,"VOTE 2")) strcpy(pending,"BEGIN 4 2 777 8 0 1 11 5");
    else if (!strcmp(msg,"READY")) { ++rounds; strcpy(pending,"GO"); }
    else if (!strncmp(msg,"I ",2)) {
        unsigned f;
        char pad[17];
        assert(sscanf(msg,"I %u %16s",&f,pad)==2 && !strcmp(pad,rounds==1?"0100640000000000":"0000000000000000"));
        snprintf(pending,sizeof pending,"F %u 00000000000000000000000000000000%s0000000000000000",f,pad);
    } else if (!strcmp(msg,"TIE 120 3 3 3 3 1 0 2 0 15") ||
               !strcmp(msg,"TIE 12 1 1 1 1 0 0 0 0 15")) strcpy(pending,"SUDDEN");
    else if (!strcmp(msg,"END 12 0 0 1 0 1 0 0 1 0"))
        strcpy(pending,"RESULT 0 complete 226 7 2 10 3 3 6 0 0");
    else if (!strcmp(msg,"PLAY 2 11 HOST")) strcpy(pending,"BEGIN 2 0 123 32 0 1");
    else if (!strcmp(msg,"PING")) strcpy(pending,"PONG 4");
    else assert(0 && "unexpected command");
    return true;
}
int arena_read(void *ws,char *text,size_t cap,int timeout) {
    assert(ws==pending && strlen(pending)<cap);
    if (!*pending && timeout) usleep(1000);
    strcpy(text,pending);
    *pending=0;
    return (int)strlen(text);
}

static void tap(unsigned buttons) {
    AppPad p={buttons,128,128,128,128,0,0,1};
    arena_input(p,1000);
    p.buttons=0;
    arena_input(p,2000);
}

static ArenaView show(int expected) {
    ArenaView v;
    for (int i=0;i<2500;i++) {
        arena_snapshot(&v);
        if (v.screen==expected && (expected!=ARENA_HOME || v.connected)) break;
        usleep(1000);
    }
    assert(v.screen==expected && (expected!=ARENA_HOME || v.connected));
    Ui ui={.show_fps=1,.show_debug=1};
    UiStats st={.gx_fps=60,.generated_fps=60};
    UiPanels p=ui_draw(&ui,pixels,1920,&st);
    if (v.native) assert(p.count==2 && !p.cutout);
    else if (expected==ARENA_PLAY) assert(p.count==3 && p.cutout);
    else assert(p.count==1 && !p.cutout && p.rects[0].w==1920 && p.rects[0].h==1080);
    assert(ui_draw(&ui,pixels,1920,&st).count==p.count);
    for (int i=0;i<p.count;i++) {
        UiRect r=p.rects[i];
        assert(r.x>=0 && r.y>=0 && r.w>0 && r.h>0 && r.x+r.w<=1920 && r.y+r.h<=1080);
    }
    return v;
}

int main(void) {
    enum {TRI=4096,CIRCLE=8192,X=16384,SQUARE=32768,RIGHT=32,DOWN=64,UP=16};
    alarm(20);
    for (int i=0;i<25;i++) {
        int fighter=portrait_ids[i];
        assert(portrait_index(fighter)==i);
        assert(portrait_step(portrait_step(fighter,1,0),-1,0)==fighter);
        assert(portrait_step(portrait_step(fighter,0,1),0,-1)==fighter);
    }
    char dir[]="build/check/profile-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    assert(!mkdir("profiles",0700) && !mkdir("profiles/00000001",0700));
    ArenaPlan plan;
    arena_init(".",1);
    assert(!arena_wait_at_menu(true,false,&plan)); // title or movie
    tap(TRI);
    assert(!arena_active());
    assert(!arena_wait_at_menu(false,false,&plan)); // other scenes
    tap(TRI);
    assert(!arena_active() && !arena_wait_at_menu(true,true,&plan));
    tap(TRI);
    assert(show(ARENA_HOME).online==4);
    tap(UP);tap(X);
    assert(show(ARENA_STATS).stats.xp==190);
    tap(CIRCLE);tap(UP);tap(TRI);
    show(ARENA_CODE);
    tap(UP);tap(X);tap(SQUARE);
    for (int i=0;i<6;i++) tap(X);
    assert(show(ARENA_PICK).mode==4);
    for (int i=0;i<5;i++) tap(RIGHT);
    assert(show(ARENA_PICK).pick==ZELDA_ID);
    tap(SQUARE);
    assert(show(ARENA_PICK).pick==SHEIK_ID);
    for (int i=0;i<4;i++) tap(RIGHT);
    assert(show(ARENA_PICK).pick==2);
    tap(RIGHT);tap(X);
    ArenaView v=show(ARENA_LOBBY);
    assert(v.seat==2 && v.count==4 && v.seats[2].fighter==11 && !strcmp(v.seats[2].name,"Client"));
    tap(RIGHT);tap(DOWN);
    assert(show(ARENA_LOBBY).cursor==3);
    tap(RIGHT);tap(X);
    show(ARENA_LOAD);
    assert(arena_wait_at_menu(true,false,&plan) && plan.seat==2 && plan.stage==8 && plan.seed==777);
    assert(arena_ready());
    show(ARENA_PLAY);
    arena_pad(0x0100640000000000ULL);
    for (unsigned i=0;i<120;i++) {
        uint64_t pads[4];
        assert(arena_exchange(i,0,pads));
        assert(pads[2]==(i<ARENA_DELAY?0:0x0100640000000000ULL));
        assert(!pads[0] && !pads[1] && !pads[3]);
    }
    unsigned tied[]={3,3,3,3},ko[]={1,0,2,0};
    for (int t=1;t<=2;t++) {
        arena_tie(t==1?120:12,15,tied,ko);
        v=show(ARENA_LOAD);
        assert(v.native==3 && v.stats.xp==190);
        assert(arena_ready());
        v=show(ARENA_PLAY);
        assert(!v.native && v.sudden==t && v.stats.xp==190 && !strcmp(v.code,"000000"));
        for (unsigned i=0;i<12;i++) {
            uint64_t pads[4];
            assert(arena_exchange(i,0,pads));
            assert(!pads[0] && !pads[1] && !pads[2] && !pads[3]);
        }
        for (int i=0;i<4;i++) {tied[i]=1;ko[i]=0;}
    }
    unsigned falls[]={0,1,0,1},kos[]={0,0,1,0};
    arena_end(12,0,falls,kos);
    v=show(ARENA_RESULT);
    assert(v.stats.xp==226 && v.stats.kos==10 && v.seats[2].wins==7 && v.seats[2].level==3);
    assert(v.native==1 && v.gained==36);
    assert(arena_presentation(2));
    tap(CIRCLE); // a button still held at the KO cannot leave the room
    assert(show(ARENA_RESULT).native==2);
    // The native viewport is the middle 1440 columns. Even with every
    // diagnostic enabled the profile rails must stay in the black bars.
    usleep(2600000);
    Ui ui={.show_fps=1,.show_debug=1};
    UiStats state={.gx_fps=60};
    UiPanels p=ui_draw(&ui,pixels,1920,&state);
    assert(p.count==4 && p.rects[0].x+p.rects[0].w<=240 && p.rects[1].x>=1680);
    state.wide_frame=1;
    assert(ui_draw(&ui,pixels,1920,&state).count==2);
    assert(!arena_presentation(0));
    assert(!show(ARENA_RESULT).native);
    arena_returned();
    tap(CIRCLE);
    arena_shutdown();
    arena_init(".",1);
    assert(!arena_wait_at_menu(true,true,&plan));
    tap(TRI);
    assert(show(ARENA_HOME).pick==11);
    tap(SQUARE);tap(X);
    show(ARENA_ERROR); // Unsolicited match without a lobby must fail closed.
    assert(!arena_wait_at_menu(true,true,&plan));
    arena_shutdown();
    assert(sessions==2);
    assert(!unlink("profiles/00000001/arena.key") && !unlink("profiles/00000001/fighter.ini"));
    assert(!rmdir("profiles/00000001") && !rmdir("profiles") && !chdir("../../..") && !rmdir(dir));
    puts("Online menu, profile, team input delay and result tests passed");
}
