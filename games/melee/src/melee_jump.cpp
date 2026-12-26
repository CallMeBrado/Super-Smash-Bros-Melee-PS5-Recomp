/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "melee_jump.h"
#include "runtime.h"

static thread_local MeleeJump *active;
extern "C" void __real_fn_80322840(CPU *);

void melee_arm(MeleeJump *frame,CPU *c)
{
    if (active!=frame) {
        frame->parent=active;
        active=frame;
    }
    frame->owner=c;
    frame->address=c->r[3];
    frame->stack=c->r[1];
    frame->resume=c->lr;
#ifdef GCN_CALL_TRACE
    frame->depth=c->depth;
#endif
}

void melee_disarm(MeleeJump *frame)
{
    if (active==frame) active=frame->parent;
}

extern "C" void __wrap_fn_80322840(CPU *c)
{
    /* The original function restores nonvolatile registers, CR, FPSCR,
     * LR, r1 and the result in r3. Transfer native control to the same
     * caller before any callback epilogue can use the restored stack. */
    MeleeJump *target=active;
    while (target && (target->owner!=c || target->address!=c->r[3]))
        target=target->parent;
    if (!target) fatal("Melee longjmp without a matching guest frame at %08X",c->lr);
    __real_fn_80322840(c);
    if (target->resume!=c->lr || target->stack!=c->r[1])
        fatal("Melee longjmp has an invalid destination at %08X",c->lr);
    active=target;
#ifdef GCN_CALL_TRACE
    c->depth=target->depth;
#endif
    GCN_LONGJMP(target->native,1);
}
