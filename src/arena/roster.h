/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* External fighter IDs arranged in the unlocked GALE01 character-select
 * rows. Zelda and Sheik share a portrait, with both choices available. */
static const unsigned char portrait_ids[]={
    22,8,7,5,12,17,1,0,25,
    20,2,11,14,4,16,18,6,21,
    24,13,15,10,3,9,23
};
enum { ZELDA_ID=18, SHEIK_ID=19 };
static inline int portrait_index(int fighter) {
    if (fighter==SHEIK_ID) fighter=ZELDA_ID;
    for (int i=0;i<25;i++) if (portrait_ids[i]==fighter) return i;
    return 0;
}
static inline int portrait_step(int fighter,int dx,int dy) {
    int n=portrait_index(fighter),row=n/9;
    int col=n%9+(row==2);
    if (dy) {
        row=(row+dy+3)%3;
        if (row==2 && (col==0 || col==8)) row=(row+dy+3)%3;
    }
    int width=row==2 ? 7 : 9;
    return portrait_ids[9*row+(col-(row==2)+dx+width)%width];
}
