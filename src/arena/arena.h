/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "app.h"
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum ArenaScreen { ARENA_CLOSED, ARENA_HOME, ARENA_PICK, ARENA_CODE, ARENA_STATS,
                   ARENA_SEARCH, ARENA_LOBBY, ARENA_LOAD, ARENA_PLAY, ARENA_RESULT, ARENA_ERROR };
enum { ARENA_ROSTER=26, ARENA_DELAY=5, ARENA_MAX=18000 };
typedef struct {
    unsigned xp,wins,losses,kos,falls,singles,doubles,forfeits,draws;
} ArenaStats;
typedef struct {
    char name[25];
    int fighter,level,wins,losses,vote;
} ArenaSeat;
typedef struct {
    int screen,available,connected,online,mode,pick,cursor,action,seat,count;
    int stages[4],stage,winner,seconds,leaving;
    char code[8],notice[80],name[25];
    ArenaStats stats;
    ArenaSeat seats[4];
    unsigned gained;
    int native; /* 1 during GAME, 2 during results, 3 on the way to Sudden Death. */
    int sudden; /* Number of tiebreak rounds in this match. */
} ArenaView;
typedef struct {
    unsigned size,seat,seed,stage,fighters[4];
} ArenaPlan;

/* Display thread. Title data never leaves the console. */
void arena_init(const char *root,int32_t user);
bool arena_input(AppPad p,uint64_t now);
void arena_snapshot(ArenaView *view);
void arena_shutdown(void);
bool arena_active(void);
void arena_pad(uint64_t pad);

/* Only the guest thread can change scenes or commit simulated frames. */
bool arena_wait_at_menu(bool can_wait,bool main_menu,ArenaPlan *plan);
bool arena_ready(void);
bool arena_exchange(unsigned tick,uint32_t digest,uint64_t pads[4]);
void arena_tie(unsigned ticks,unsigned mask,const unsigned falls[4],const unsigned kos[4]);
void arena_end(unsigned ticks,unsigned winner,const unsigned falls[4],const unsigned kos[4]);
void arena_failure(const char *why);
bool arena_presentation(int phase);
void arena_returned(void);
#ifdef __cplusplus
}
#endif
