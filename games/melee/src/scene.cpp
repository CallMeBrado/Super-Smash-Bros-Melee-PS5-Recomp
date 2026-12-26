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
    bool fight=((major==2 || major==0x1c) && minor==2) ||
               (major==0x18 && (minor==1 || minor==3));
    uint32_t frame=fight ? mem_r32(0x8046B6C4) : 0;
    sample.store((major<<40)|(minor<<32)|frame,std::memory_order_relaxed);
    __real_fn_8033DB4C(c);
}
extern "C" uint64_t melee_scene(void) { return sample.load(std::memory_order_relaxed); }

// Report guest return addresses only when the dispatcher would terminate.
// Use the caller's stack on the calling thread. No heap or card dumps.
extern "C" void __real_call_indirect(CPU *, uint32_t);
extern "C" void __wrap_call_indirect(CPU *c, uint32_t target)
{
    if (target<0x80003100 || target>=0x803C0000) {
        if (auto f=std::fopen(GCF_DATA_DIR "/dispatch.txt","w")) {
            std::fprintf(f,"target=%08x lr=%08x ctr=%08x  scene=%llx\n",target,c->lr,c->ctr,
                         (unsigned long long)melee_scene());
            for (unsigned i=0;i<32;i++) std::fprintf(f,"r%u=%08x%c",i,c->r[i],i%4==3?'\n':' ');
            for (uint32_t a=c->r[1],i=0;i<28 && a>=0x80000000 && a<0x817ffff8 && !(a&3);++i) {
                std::fprintf(f,"%08x: %08x\n",a,mem_r32(a+4));
                uint32_t next=mem_r32(a);
                if (next<=a) break;
                a=next;
            }
            std::fclose(f);
        }
    }
    __real_call_indirect(c,target);
}
#endif
