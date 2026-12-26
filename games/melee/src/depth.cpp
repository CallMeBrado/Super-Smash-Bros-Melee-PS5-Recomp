// SPDX-License-Identifier: GPL-3.0-or-later
// GALE01 rev 2. HSD_EraseRect sets a solid Z8 texture, then selects
// GXSetZCompLoc(true) at 0x80374BF0. This clear tests and writes depth
// before the texture stage. The generic GL path would write the texture
// value 255 / 0xffffff instead, rejecting almost every subsequent draw.
#include "recomp.h"

extern "C" void __real_fn_8034056C(CPU *);

extern "C" void __wrap_fn_8034056C(CPU *cpu)
{
    // Omit only this call's late depth replacement. Keep the geometry's
    // projected depth and all of the game's Z tests and depth writes.
    constexpr uint32_t erase_return=0x80374B98u;
    constexpr uint32_t replace=2, z8=0x11, disable=0;
    if (cpu->lr==erase_return && cpu->r[3]==replace && cpu->r[4]==z8 && cpu->r[5]==0)
        cpu->r[3]=disable;
    __real_fn_8034056C(cpu);
}
