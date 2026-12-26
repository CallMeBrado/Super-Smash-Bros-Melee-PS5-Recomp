// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the user's recompiled guest save function and stage callback.
// The native frame must resume at the save site, never in the callback.
#include "runtime.h"
#include "melee_jump.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

extern "C" void fn_803227CC(CPU *);
extern "C" void fn_801C82E8(CPU *);
extern "C" void fn_80322840(CPU *);

static CPU cpu;
static constexpr uint32_t context=0x8049EE40, stack=0x804EEA60, resume=0x801C843C;
static constexpr uint32_t value=0x80C4C0C0, slot=0x804EEA74;

static void run(bool stage)
{
    MeleeJump frame{};
    cpu.r[1]=stack;
    cpu.r[3]=context;
    cpu.r[24]=0x43300000;
    cpu.r[31]=0x12345678;
    cpu.lr=resume;
    melee_arm(&frame,&cpu);
    if (GCN_SETJMP(frame.native)==0) {
        fn_803227CC(&cpu);
        assert(cpu.r[3]==0 && cpu.lr==resume);
        cpu.r[1]-=256;
        cpu.lr=0x80364638;
        cpu.r[24]=0;
        cpu.r[31]=0;
        if (stage) {
            cpu.r[3]=value;
            cpu.r[4]=slot;
            fn_801C82E8(&cpu);
        } else {
            cpu.r[3]=context;
            cpu.r[4]=0;
            fn_80322840(&cpu);
        }
        std::abort();
    }
    assert(cpu.r[1]==stack && cpu.lr==resume && cpu.r[3]==1);
    assert(cpu.r[24]==0x43300000 && cpu.r[31]==0x12345678);
    if (stage) assert(mem_r32(slot)==value);
    melee_disarm(&frame);
}

int main()
{
    mem_init();
    for (int i=0;i<256;i++) {
        mem_w32(slot,0);
        run(true);
        run(false);
    }
    std::puts("Melee stage callback and zero-result longjmp passed 512 restores");
    std::fflush(nullptr);
    std::_Exit(0);
}
