// SPDX-License-Identifier: GPL-3.0-or-later
// GALE01 1.02 only. Where the player is, for the anonymous reports.
#include "guest.h"
#include "runtime.h"
#include <cstdio>

unsigned guest_context(char *stage,size_t size)
{
    // Fixed addresses, one aligned load each and no pointers to follow, so
    // the display thread can read them while the game runs.
    const unsigned major=mem_r8(0x80479D30), minor=mem_r8(0x80479D33);
    const bool fight=(major==2 && (minor==2 || minor==3)) || (major==0x1c && minor==2) ||
                     (major==0x18 && (minor==1 || minor==3)) ||
                     (major==3 && minor<0x80 && (minor&7)==1);
    static const char *const names[]={
        "Fountain of Dreams","Pokemon Stadium","Princess Peach's Castle","Kongo Jungle","Brinstar",
        "Corneria","Yoshi's Story","Onett","Mute City","Rainbow Cruise","Jungle Japes","Great Bay",
        "Hyrule Temple","Brinstar Depths","Yoshi's Island","Green Greens","Fourside","Mushroom Kingdom",
        "Mushroom Kingdom II","","Venom","Poke Floats","Big Blue","Icicle Mountain","","Flat Zone",
        "Dream Land N64","Yoshi's Island N64","Kongo Jungle N64","Battlefield","Final Destination"};
    const char *name="";
    if (fight) {
        // The external stage ID last loaded, as Stage_80225194 returns it.
        const unsigned id=mem_r32(0x804D49E8);
        name=id>=2 && id<=32 && *names[id-2] ? names[id-2] : "In a match";
    }
    snprintf(stage,size,"%s",name);
    return fight ? 60 : 0;
}
