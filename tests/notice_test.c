/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A dashboard message must never cover an online match. It waits, then
 * appears once Online Play ends. */
#include "../src/app.c"
#include <assert.h>

static bool online, waiting;
bool arena_active(void) { return online; }
bool reports_notice(char *out,size_t size)
{
    if (!waiting) return false;
    waiting=false;
    snprintf(out,size,"Hello");
    return true;
}

int main(void)
{
    const uint64_t second=1000000;
    Ui *u=&app.ui;
    u->notifications=1;
    show_notice(second);
    assert(!u->notice[0]);

    online=waiting=true;
    show_notice(2*second);
    assert(!u->notice[0] && waiting);
    online=false;
    show_notice(60*second);
    assert(!strcmp(u->notice,"Hello") && !waiting);
    show_notice(68*second-1);
    assert(u->notice[0]);
    show_notice(68*second);
    assert(!u->notice[0]);

    /* Going online or switching notifications off hides one at once. */
    for (int off=0;off<2;off++) {
        waiting=true;
        show_notice(70*second);
        assert(u->notice[0]);
        if (off) u->notifications=0;
        else online=true;
        waiting=true;
        show_notice(71*second);
        assert(!u->notice[0] && waiting);
        online=false;
    }
    u->notifications=1;
    show_notice(72*second);
    assert(u->notice[0]);
    puts("Dashboard messages stay out of Online Play");
}
