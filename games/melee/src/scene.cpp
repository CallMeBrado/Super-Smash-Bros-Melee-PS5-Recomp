// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef MELEE_BENCH
#include "runtime.h"
#include <atomic>
#include "game_config.h"

// Optional stress-test selector. Only the benchmark build links this
// hook. Consume the normal RNG call, then use an unlocked entry from the
// game's own sorted stage list for the first exhibition. The title's
// consecutive-stage check and every gameplay RNG call stay intact.
static unsigned demo_stage;
extern "C" void melee_test_stage(unsigned stage) { demo_stage=stage; }
extern "C" void __real_fn_80380580(CPU *);
extern "C" void __wrap_fn_80380580(CPU *c)
{
    bool select=demo_stage && c->lr==0x801BF390 && c->r[3]==8;
    __real_fn_80380580(c);
    if (!select) return;
    const unsigned requested=demo_stage;
    demo_stage=0;
    const uint32_t list=c->r[30];
    if (list<0x80000000 || list>0x817fff80 || list!=c->r[1]+0x40 ||
        mem_r16(0x8049E554)==requested) return;
    for (uint32_t i=0;i<29;i++) {
        unsigned index=mem_r32(list+i*4);
        if (index>=29) break;
        if (mem_r16(0x803B7808+2*index)==requested) {
            c->r[3]=i;
            break;
        }
    }
}

// Read the scene and match getters on the guest thread at GXCopyDisp.
static std::atomic<uint64_t> sample{0xffff00000000ull};
static std::atomic<unsigned> sudden_checks{0};
extern "C" void __real_fn_8033DB4C(CPU *);
extern "C" void __wrap_fn_8033DB4C(CPU *c)
{
    uint64_t major=mem_r8(0x80479D30), minor=mem_r8(0x80479D33);
    bool fight=(major==3 && minor<0x80 && (minor&7)==1) ||
               (major==2 && (minor==2 || minor==3)) || (major==0x1c && minor==2) ||
               (major==0x18 && (minor==1 || minor==3));
    uint32_t frame=fight ? mem_r32(0x8046B6C4) : 0;
    // Record the slots observed on one stock at 300% on the guest thread.
    // The display thread only reads the resulting mask, never guest memory.
    if (major==2 && minor==3) {
        unsigned mask=0;
        for (unsigned i=0;i<4;i++) {
            const uint32_t p=0x80453080+i*0xe90;
            if (mem_r8(p+0x8e)==1 && mem_r16(p+0x60+2*(mem_r8(p+12)&1))==300) mask|=1u<<i;
        }
        sudden_checks.store(mask,std::memory_order_relaxed);
    } else sudden_checks.store(0,std::memory_order_relaxed);
    sample.store((major<<40)|(minor<<32)|frame,std::memory_order_relaxed);
    __real_fn_8033DB4C(c);
}
extern "C" uint64_t melee_scene(void) { return sample.load(std::memory_order_relaxed); }
extern "C" unsigned melee_sudden_checks(void) { return sudden_checks.load(std::memory_order_relaxed); }
#endif
