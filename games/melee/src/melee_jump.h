/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "recomp.h"

/* A guest jmp_buf stores PowerPC registers. Its native continuation has
 * to live in the translated caller's own stack frame. Never put a host
 * pointer in guest RAM. Each emulated thread has its own host thread. */
typedef struct MeleeJump {
    jmp_buf native;
    struct MeleeJump *parent;
    CPU *owner;
    uint32_t address, stack, resume;
#ifdef GCN_CALL_TRACE
    uint32_t depth;
#endif
} MeleeJump;

#ifdef __cplusplus
extern "C" {
#endif
void melee_arm(MeleeJump *frame,CPU *cpu);
void melee_disarm(MeleeJump *frame);
#ifdef __cplusplus
}
#endif
