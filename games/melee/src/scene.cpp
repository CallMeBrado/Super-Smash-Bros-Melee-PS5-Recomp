// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef MELEE_BENCH
#include "runtime.h"
#include <atomic>
#include "game_config.h"

// Sample on the guest thread at GXCopyDisp, never from a racing display
// thread. Addresses verified against the GALE01 rev 2 scene and match getters.
static std::atomic<uint64_t> sample{0xffff00000000ull};
extern "C" void __real_fn_8033DB4C(CPU *);
extern "C" void __wrap_fn_8033DB4C(CPU *c)
{
    uint64_t major=mem_r8(0x80479D30), minor=mem_r8(0x80479D33);
    bool fight=(major==3 && minor<0x80 && (minor&7)==1) ||
               ((major==2 || major==0x1c) && minor==2) ||
               (major==0x18 && (minor==1 || minor==3));
    uint32_t frame=fight ? mem_r32(0x8046B6C4) : 0;
    sample.store((major<<40)|(minor<<32)|frame,std::memory_order_relaxed);
    __real_fn_8033DB4C(c);
}
extern "C" uint64_t melee_scene(void) { return sample.load(std::memory_order_relaxed); }
#endif
