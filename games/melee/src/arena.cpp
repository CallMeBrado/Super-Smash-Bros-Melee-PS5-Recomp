// SPDX-License-Identifier: GPL-3.0-or-later
// GALE01 1.02. The display and network workers never access guest memory.
#ifdef MELEE_ONLINE
#include "runtime.h"
#include "arena/arena.h"
#include <cstring>
#include <algorithm>

extern "C" {
void fn_801BF3F8(CPU *);
void fn_80167A64(CPU *);
void fn_80167A14(CPU *);
void __real_fn_800198E0(CPU *);
void __real_fn_8001CDB4(CPU *);
void __real_fn_801A55EC(CPU *);
void __real_fn_8016E934(CPU *);
void __real_fn_801B15C8(CPU *);
void __real_fn_801B16C8(CPU *);
void __real_fn_8015D00C(CPU *);
}

namespace {
constexpr uint32_t mode=0x80479d30, demo=0x8049e548, padlib=0x804c1f78;
constexpr uint32_t player(unsigned i) {return 0x80453080+i*0xe90;}
enum Phase {Local,Entering,Loading,Playing,GameOver,Victory,Leaving};
Phase phase=Local;
ArenaPlan plan{};
unsigned ticks,winning_side;
uint8_t old_demo[16];

void exit_scene() { mem_w32(mode+0x34,1); }
void stop(const char *message) {
    if (message) arena_failure(message);
    phase=Leaving;
    exit_scene();
}

unsigned costume(unsigned slot) {
    unsigned n=0;
    for (unsigned i=0;i<slot;i++) n+=plan.fighters[i]==plan.fighters[slot];
    return n;
}

uint32_t fingerprint() {
    // Compare gameplay state, never host timing, render state or pointers.
    uint32_t h=2166136261u;
    auto add=[&](uint32_t n) { h=(h^n)*16777619u; };
    add(mem_r32(0x8046b6c4));
    for (unsigned i=0;i<plan.size;i++) {
        auto p=player(i);
        add(mem_r8(p+0x8e)); add(mem_r16(p+0x60));
        add(mem_r32(p+0x10)); add(mem_r32(p+0x14));
    }
    return h;
}

bool finish() {
    if (ticks<120) return false;
    unsigned alive[2]{},damage[2]{},falls[4]{},kos[4]{};
    for (unsigned i=0;i<plan.size;i++) {
        auto p=player(i);
        unsigned stocks=mem_r8(p+0x8e);
        if (stocks>3) {stop("Invalid stock count.");return true;}
        alive[i%2]+=stocks;
        if (stocks) damage[i%2]+=mem_r16(p+0x60+2*(mem_r8(p+12)&1));
        falls[i]=3-stocks;
        for (unsigned j=0;j<plan.size;j++)
            if (i%2!=j%2) kos[i]+=mem_r32(p+0x70+j*4);
    }
    if (alive[0] && alive[1] && ticks<ARENA_MAX) return false;
    unsigned winner=alive[0]!=alive[1] ? unsigned(alive[1]>alive[0]) :
        damage[0]!=damage[1] ? unsigned(damage[1]<damage[0]) : 2;
    winning_side=winner;
    arena_end(ticks,winner,falls,kos);
    if (winner==2 || !arena_presentation(1)) stop(nullptr);
    else {
        phase=GameOver;
        if (alive[0] && alive[1]) mem_w8(0x8046b6a8,1); // native time-up
    }
    return true;
}
void write_pads(const uint64_t pads[4]) {
    auto raw=mem_r32(padlib+8)+mem_r8(padlib+1)*48;
    if (raw<0x80000000 || raw>0x817fffd0) {stop("Controller queue unavailable.");return;}
    if (!ticks) std::memset(mem_ptr(padlib+0x34),0,3*0x110);
    // Replace the next PADStatus before HSD applies deadzones, analog
    // triggers and button edges. No menu shortcuts or Start on the wire.
    for (unsigned i=0;i<4;i++) {
        uint32_t dest=raw+12*i;
        for (unsigned b=0;b<8;b++) mem_w8(dest+b,uint8_t(pads[i]>>(56-8*b)));
        mem_w16(dest+8,0);
        mem_w8(dest+10,i<plan.size?0:0xff);
    }
}

void drive() {
    uint64_t pads[4]={};
    if (phase==Playing && !finish()) {
        if (!arena_exchange(ticks,ticks%60==0 ? fingerprint() : 0,pads)) {
            stop(nullptr);
            return;
        }
        write_pads(pads);
        ++ticks;
    } else if (phase==GameOver || phase==Victory) {
        // After the final input all clients run the same unmodified
        // ending locally. There are no more frame packets or scores.
        if (!arena_presentation(phase==GameOver ? 1 : 2)) stop(nullptr);
        else write_pads(pads);
    }
}
}

extern "C" void __wrap_fn_800198E0(CPU *c) {
    const unsigned major=mem_r8(mode),minor=mem_r8(mode+3);
    if (phase==Local) {
        bool allowed=major==0 || major==1 || (major==0x18 && (minor==0 || minor==2));
        if (arena_wait_at_menu(allowed,&plan)) {
            phase=Entering;
            exit_scene();
        }
    } else if (major==2 && ((minor==2 && (phase==Playing || phase==GameOver)) ||
                           (minor==4 && phase==Victory))) {
        drive();
    }
    __real_fn_800198E0(c);
}

// Only change modes at the normal post-scene transition, after all
// in-flight DVD and graphics work has passed through the original exit.
extern "C" void __wrap_fn_8001CDB4(CPU *c) {
    bool transition=c->lr==0x801A41D8;
    __real_fn_8001CDB4(c);
    if (!transition) return;
    if (phase==Playing || phase==Loading) stop("Match ended before confirmation.");
    if (phase==GameOver || (phase==Victory && mem_r8(mode+3)!=4)) phase=Leaving;
    if (phase==Entering || phase==Leaving) {
        mem_w8(mode+1,phase==Entering ? 2 : 0);
        mem_w8(mode+12,1);
        if (phase==Leaving) {
            phase=Local;
            arena_returned();
        }
    }
}

extern "C" void __wrap_fn_801A55EC(CPU *c) {
    __real_fn_801A55EC(c);
    if (phase!=Entering) return;
    phase=Loading;
    CPU saved=*c;
    std::memcpy(old_demo,mem_ptr(demo),sizeof old_demo);
    for (unsigned i=0;i<4;i++) {
        mem_w8(demo+i,i<plan.size?plan.fighters[i]:0x21);
        mem_w8(demo+4+i,i<plan.size?costume(i):0);
    }
    mem_w16(demo+12,plan.stage);
    fn_801BF3F8(c);
    std::memcpy(mem_ptr(demo),old_demo,sizeof old_demo);
    *c=saved;
    mem_w8(mode+3,2);
}

// The VS scene exit has already computed its complete results payload.
// Use the original enter-results callback, without committing offline
// statistics, starting challenger events or opening a card save prompt.
extern "C" void __wrap_fn_801B15C8(CPU *c) {
    if (phase==Local) { __real_fn_801B15C8(c); return; }
    if (phase!=GameOver) return;
    const auto data=mem_r32(c->r[3]+0x14);
    const auto result=data+12;
    const bool team=plan.size==4;
    if (data==0x80479d98 && mem_r8(result+6)==unsigned(team) &&
        mem_r8(result+(team?14:13))==1 && mem_r8(result+(team?22:16))==winning_side &&
        arena_presentation(2)) {
        mem_w8(mode+5,5); // next minor 4 encoded as scene + 1
        phase=Victory;
    } else {
        arena_presentation(0);
        phase=Leaving;
    }
}

extern "C" void __wrap_fn_801B16C8(CPU *c) {
    if (phase==Local) __real_fn_801B16C8(c);
    else phase=Leaving;
}

extern "C" void __wrap_fn_8015D00C(CPU *c) {
    // The VS scene also marks fighters as played before its exit callback.
    if (phase==Local || c->lr!=0x8016eb9c) __real_fn_8015D00C(c);
}

extern "C" void __wrap_fn_8016E934(CPU *c) {
    bool online=phase==Loading;
    if (online) {
        auto b=c->r[3];
        CPU saved=*c;
        fn_80167A64(c); // built-in rule and fighter defaults
        c->r[3]=b+0x60;
        fn_80167A14(c);
        mem_w8(b,0x30);
        mem_w8(b+1,0x20);
        mem_w8(b+2,mem_r8(b+2)|0x80);
        mem_w8(b+4,mem_r8(b+4)|0x40);
        mem_w8(b+8,plan.size==4);
        mem_w8(b+11,0xff);
        mem_w16(b+14,plan.stage);
        mem_w32(b+0x20,0);
        mem_w32(b+0x24,0);
        for (unsigned i=0;i<plan.size;i++) {
            unsigned fighter=b+0x60+0x24*i;
            mem_w8(fighter,plan.fighters[i]);
            mem_w8(fighter+1,0);
            mem_w8(fighter+2,3);
            mem_w8(fighter+3,costume(i));
            mem_w8(fighter+9,i%2);
        }
        mem_w32(mem_r32(0x804d5f94),plan.seed);
        *c=saved;
    }
    __real_fn_8016E934(c);
    if (online) {
        ticks=0;
        phase=Playing;
        mem_w32(mem_r32(0x804d5f94),plan.seed);
        arena_ready(); // A cancelled load leaves on the first scene tick.
    }
}
#endif
