/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifdef MELEE_ONLINE
#include "arena/arena.h"
#include "arena/net.h"
#include "arena/roster.h"
#include "random_bytes.h"
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __PROSPERO__
extern int melee_online_user(int32_t user,char name[64]);
#endif

enum { RING=64 };
typedef struct { unsigned n; uint64_t pad[4]; } Frame;
static struct {
    ArenaView ui;
    ArenaPlan plan;
    Frame frames[RING];
    unsigned read,write,next;
    char queue[RING][160],profile[592],preference[592];
    bool closing,stopped,started,launched,go,done,pending,tie_pending;
    uint64_t hold,deadline,link_deadline,repeat;
    int32_t user;
    int expected;
    unsigned previous;
    pthread_t thread;
} a;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static _Atomic uint64_t local_pad;
static _Atomic bool available,visible;

static uint64_t micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}

static void screen(int page,const char *note) {
    if (page!=ARENA_RESULT) a.ui.native=0;
    if (page==ARENA_LOBBY || page==ARENA_HOME || page==ARENA_CLOSED) {
        a.ui.sudden=0;
        a.tie_pending=false;
    }
    a.ui.screen=page;
    a.ui.cursor=0;
    a.ui.leaving=0;
    a.hold=0;
    snprintf(a.ui.notice,sizeof a.ui.notice,"%s",note ? note : "");
    visible=page!=ARENA_CLOSED;
    pthread_cond_broadcast(&changed);
}
static void failed(const char *reason) {
    a.done=true;
    a.ui.native=0;
    a.closing=true;
    if (a.ui.screen!=ARENA_CLOSED)
        screen(ARENA_ERROR,reason);
    pthread_cond_broadcast(&changed);
}
static void queue(const char *format,...) {
    if (a.write-a.read>=RING) { failed("Connection is behind."); return; }
    va_list args;
    va_start(args,format);
    int n=vsnprintf(a.queue[a.write%RING],160,format,args);
    va_end(args);
    if (n<=0 || n>=160) { failed("Message error."); return; }
    ++a.write;
}

static const char hex[]="0123456789abcdef";
static void encode(char *out,const unsigned char *data,unsigned n) {
    for (unsigned i=0;i<n;i++) {out[2*i]=hex[data[i]>>4];out[2*i+1]=hex[data[i]&15];}
    out[2*n]=0;
}

static bool token(char key[65]) {
    if (!a.profile[0]) return false;
    unsigned char buf[32];
    FILE *f=fopen(a.profile,"rb");
    if (f) {
        bool ok=fread(buf,1,32,f)==32 && fgetc(f)==EOF && !ferror(f);
        fclose(f);
        if (!ok) return false;
    } else {
        if (errno!=ENOENT || !random_bytes(buf,32)) return false;
        char temp[610];
        snprintf(temp,sizeof temp,"%s.tmp",a.profile);
        int fd=open(temp,O_WRONLY|O_CREAT|O_TRUNC,0600);
        if (fd<0) return false;
        bool ok=write(fd,buf,32)==32 && fsync(fd)==0;
        if (close(fd) || !ok || rename(temp,a.profile)) {unlink(temp);return false;}
    }
    encode(key,buf,sizeof buf);
    return true;
}

static bool valid_stage(int id) {
    return id==2 || id==3 || id==8 || id==28 || id==31 || id==32;
}
static bool stats(char *s,ArenaStats *v) {
    return sscanf(s,"%u %u %u %u %u %u %u %u %u",&v->xp,&v->wins,&v->losses,&v->kos,&v->falls,
                  &v->singles,&v->doubles,&v->forfeits,&v->draws)==9;
}
static bool roster(char *s) {
    int n,size,seat,sec,at;
    char code[8];
    int *st=a.ui.stages;
    if (sscanf(s,"%d %7s %d %d %d %d %d %d %d%n",&size,code,&seat,&sec,st,st+1,st+2,st+3,&n,&at)!=9 ||
        (size!=2 && size!=4) || n<1 || n>size || seat<0 || seat>=size || sec<0 || sec>12) return false;
    for (int i=0;i<4;i++) if (!valid_stage(st[i])) return false;
    memset(a.ui.seats,0,sizeof a.ui.seats);
    for (int j=0;j<n;j++) {
        s+=at;
        int i;
        char name[49];
        ArenaSeat tmp={0};
        if (sscanf(s," %d %48s %d %d %d %d %d%n",&i,name,&tmp.fighter,&tmp.level,&tmp.wins,
                   &tmp.losses,&tmp.vote,&at)!=7 || i<0 || i>=size || tmp.fighter<0 ||
            tmp.fighter>=ARENA_ROSTER || tmp.vote < -1 || tmp.vote>=4 || strlen(name)%2) return false;
        for (unsigned k=0;k<strlen(name)/2;k++) {
            char byte[3]={name[2*k],name[2*k+1],0};
            int b=(int)strtol(byte,NULL,16);
            tmp.name[k]=b>=32 && b<127 ? (char)b : '?';
        }
        a.ui.seats[i]=tmp;
    }
    if (a.ui.screen!=ARENA_LOBBY) {
        a.go=false;
        screen(ARENA_LOBBY,"");
    }
    if (!sec) a.deadline=0;
    else if (!a.deadline) a.deadline=micros()+(uint64_t)sec*1000000;
    a.ui.mode=size;
    a.ui.seat=seat;
    a.ui.count=n;
    strcpy(a.ui.code,code);
    return true;
}
static bool message(char *s) {
    if (!strncmp(s,"ME ",3)) {
        int at;
        if (sscanf(s+3,"%d%n",&a.ui.online,&at)!=1 || !stats(s+3+at,&a.ui.stats)) return false;
        a.ui.connected=1;
        a.link_deadline=micros()+12000000;
        a.ui.notice[0]=0;
        return true;
    }
    if (!strncmp(s,"PONG ",5)) return sscanf(s+5,"%d",&a.ui.online)==1;
    if (!strncmp(s,"ERROR ",6)) {failed(s+6);return true;}
    if (a.ui.screen==ARENA_CLOSED) return true;
    if (!strncmp(s,"ROOM ",5)) return roster(s+5);
    if (!strncmp(s,"BEGIN ",6)) {
        ArenaPlan *v=&a.plan;
        memset(v,0,sizeof *v);
        int n=sscanf(s+6,"%u %u %u %u %u %u %u %u",&v->size,&v->seat,&v->seed,&v->stage,v->fighters,
                     v->fighters+1,v->fighters+2,v->fighters+3);
        if (a.ui.screen!=ARENA_LOBBY || v->size!=(unsigned)a.ui.mode || v->seat>=v->size ||
            !valid_stage(v->stage) || n!=(int)v->size+4 || v->seat!=(unsigned)a.ui.seat) return false;
        for (unsigned i=0;i<v->size;i++) if (v->fighters[i]>=ARENA_ROSTER) return false;
        a.go=a.done=a.tie_pending=false;
        a.pending=true;
        a.next=0;
        a.deadline=0;
        a.ui.stage=v->stage;
        memset(a.frames,0,sizeof a.frames);
        screen(ARENA_LOAD,"Loading the stage");
        return true;
    }
    if (!strcmp(s,"SUDDEN")) {
        if (!a.tie_pending || !a.launched || a.done || !a.go) return false;
        // Ordered transport guarantees all previous round packets arrived.
        a.tie_pending=a.go=false;
        a.next=0;
        ++a.ui.sudden;
        memset(a.frames,0,sizeof a.frames);
        local_pad=0;
        pthread_cond_broadcast(&changed);
        return true;
    }
    if (!strcmp(s,"GO") && a.ui.screen==ARENA_LOAD && a.launched && !a.done &&
        !a.go && !a.tie_pending) {
        a.go=true;
        screen(ARENA_PLAY,"");
        return true;
    }
    if (!strncmp(s,"F ",2)) {
        unsigned tick;int at;
        if (!a.go || sscanf(s+2,"%u %n",&tick,&at)!=1 || tick!=a.next || tick>=ARENA_MAX ||
            strlen(s+2+at)!=16*a.plan.size) return false;
        char *pads=s+2+at;
        Frame *dest=&a.frames[tick%RING];
        for (unsigned i=0;i<a.plan.size;i++) {
            char pad[17]={0};
            memcpy(pad,pads+16*i,16);
            if (strspn(pad,hex)!=16) return false;
            dest->pad[i]=strtoull(pad,NULL,16);
        }
        dest->n=tick;
        ++a.next;
        pthread_cond_broadcast(&changed);
        return true;
    }
    if (!strncmp(s,"RESULT ",7)) {
        unsigned previous=a.ui.stats.xp;
        char why[20]; int at;
        if ((!a.go && !a.ui.sudden) || sscanf(s+7,"%d %19s%n",&a.ui.winner,why,&at)!=2 ||
            a.ui.winner<0 || a.ui.winner>2 || !stats(s+7+at,&a.ui.stats)) return false;
        a.ui.gained=a.ui.stats.xp>previous ? a.ui.stats.xp-previous : 0;
        if (strcmp(why,"complete") || a.ui.winner!=a.expected) a.ui.native=0;
        a.done=true;
        for (int i=0;i<a.ui.mode;i++) {
            if (a.ui.winner==i%2) ++a.ui.seats[i].wins;
            else if (a.ui.winner!=2) ++a.ui.seats[i].losses;
        }
        ArenaSeat *self=&a.ui.seats[a.ui.seat];
        self->level=(int)(a.ui.stats.xp/100)+1;
        self->wins=(int)a.ui.stats.wins;
        self->losses=(int)a.ui.stats.losses;
        screen(ARENA_RESULT,!strcmp(why,"forfeit")?"Forfeit":"Match complete");
        return true;
    }
    if (!strcmp(s,"DONE") || !strcmp(s,"LEFT")) {screen(ARENA_HOME,"");return true;}
    return false;
}

static void *worker(void *arg) {
    (void)arg;
    char key[65],name[49],line[768];
    void *ws=NULL;
    if (!token(key)) {pthread_mutex_lock(&mutex);failed("Could not open your online profile.");goto cleanup;}
    pthread_mutex_lock(&mutex);
    encode(name,(unsigned char*)a.ui.name,(unsigned)strlen(a.ui.name));
    pthread_mutex_unlock(&mutex);
    ws=arena_open();
    if (!ws) {pthread_mutex_lock(&mutex);failed("Could not connect to matchmaking.");goto cleanup;}
    const char *version="2";
#if defined(MELEE_BENCH) || defined(MELEE_TIE_TEST)
    extern int melee_test_sudden(void);
    if (melee_test_sudden()) version="2T";
#endif
    snprintf(line,sizeof line,"HELLO %s %s %s",version,key,name);
    bool ok=arena_write(ws,line);
    memset(key,0,sizeof key);
    uint64_t next_ping=micros()+3000000;
    for (;;) {
        pthread_mutex_lock(&mutex);
        if (a.closing || !ok) break;
        if (a.link_deadline && micros()>a.link_deadline) {failed("Server stopped responding.");break;}
        bool send=a.write!=a.read;
        if (send) strcpy(line,a.queue[a.read++%RING]);
        pthread_mutex_unlock(&mutex);
        if (send && !arena_write(ws,line)) {ok=false;continue;}
        if (micros()>=next_ping) {
            ok=arena_write(ws,"PING");
            next_ping=micros()+3000000;
            if (!ok) continue;
        }
        int n=arena_read(ws,line,sizeof line,send ? 0 : 2);
        if (n<0) {ok=false;continue;}
        if (n>0) {
            pthread_mutex_lock(&mutex);
            ok=message(line);
            a.link_deadline=micros()+12000000;
            pthread_mutex_unlock(&mutex);
        }
    }
    if (!a.closing) failed("Matchmaking disconnected.");
cleanup:
    a.ui.connected=0;
    pthread_mutex_unlock(&mutex);
    if (ws) arena_close(ws);
    pthread_mutex_lock(&mutex);
    a.stopped=true;
    pthread_mutex_unlock(&mutex);
    return NULL;
}

void arena_init(const char *root,int32_t user) {
    memset(&a,0,sizeof a);
    available=visible=false;
    local_pad=0;
    a.user=user;
    a.ui.mode=2;
    a.ui.pick=2;
    if (!root || user<0 || user==0xff || strlen(root)>510) return;
    snprintf(a.profile,sizeof a.profile,"%s/profiles/%08x/arena.key",root,(unsigned)user);
    snprintf(a.preference,sizeof a.preference,"%s/profiles/%08x/fighter.ini",root,(unsigned)user);
#ifdef MELEE_BENCH
    extern int melee_test_online(void);
    if (melee_test_online()) {
        snprintf(a.profile,sizeof a.profile,"%s/arena-test.key",root);
        snprintf(a.preference,sizeof a.preference,"%s/arena-test.ini",root);
    }
#endif
    FILE *f=fopen(a.preference,"r");
    if (f) {int k;if (fscanf(f,"%d",&k)==1 && k>=0 && k<ARENA_ROSTER) a.ui.pick=k;fclose(f);}
}
static void open_menu(void) {
    char name[64]="Fighter";
#ifdef __PROSPERO__
#ifdef MELEE_BENCH
    extern int melee_test_online(void);
    if (melee_test_online()) strcpy(name,"ConsoleTest");
    else
#endif
    if (!melee_online_user(a.user,name)) {screen(ARENA_ERROR,"Relaunch with the current PS5 user.");return;}
#else
    if (getenv("MELEE_TEST_NAME")) snprintf(name,sizeof name,"%.24s",getenv("MELEE_TEST_NAME"));
#endif
    for (int i=0;name[i];i++) if ((unsigned char)name[i]<32 || (unsigned char)name[i]>126) name[i]='?';
    snprintf(a.ui.name,sizeof a.ui.name,"%.24s",*name?name:"Fighter");
    a.closing=a.stopped=a.done=a.go=a.pending=false;
    a.write=a.read=0;
    a.deadline=0;
    a.ui.connected=0;
    a.link_deadline=micros()+20000000;
    a.ui.online=0;
    a.ui.count=0;
    a.ui.code[0]=0;
    a.ui.stats=(ArenaStats){0};
    screen(ARENA_HOME,"Connecting...");
    arena_cancel(false);
    a.started=pthread_create(&a.thread,NULL,worker,NULL)==0;
    if (!a.started) failed("Could not start matchmaking.");
}

static void close_menu(void) {
    a.closing=a.done=true;
    arena_cancel(true);
    screen(ARENA_CLOSED,"");
}
static void play(void) {
    FILE *f=fopen(a.preference,"w");
    if (f) {fprintf(f,"%d\n",a.ui.pick);fclose(f);}
    queue("PLAY %d %d %s",a.ui.mode,a.ui.pick,a.ui.action==0 ? "-" : a.ui.action==1 ? "HOST" : a.ui.code);
    screen(ARENA_SEARCH,"Joining a room...");
}

bool arena_input(AppPad pad,uint64_t now) {
    enum {UP=16,RIGHT=32,DOWN=64,LEFT=128,X=0x4000,CIRCLE=0x2000,TRI=0x1000,SQUARE=0x8000,OPTIONS=8};
    unsigned raw=pad.connected ? pad.buttons : 0;
    if (pad.connected) {
        if (pad.lx<55) raw|=LEFT;
        if (pad.lx>200) raw|=RIGHT;
        if (pad.ly<55) raw|=UP;
        if (pad.ly>200) raw|=DOWN;
    }
    unsigned press=raw&~a.previous;
    const unsigned directions=UP|DOWN|LEFT|RIGHT;
    if ((press&directions) || !(raw&directions)) a.repeat=now+320000;
    else if (now>=a.repeat) {press|=raw&directions;a.repeat=now+115000;}
    a.previous=raw;
    pthread_mutex_lock(&mutex);
    if (a.stopped && a.started) {
        pthread_join(a.thread,NULL);
        a.started=false;
    }
    ArenaView *v=&a.ui;
    int page=v->screen;
    bool consume=(page!=ARENA_CLOSED && page!=ARENA_PLAY) || (a.launched && page==ARENA_CLOSED);
    if (page==ARENA_CLOSED) {
        if ((press&TRI) && available && !a.started && !a.launched) {open_menu();consume=true;}
    } else if (page==ARENA_PLAY) {
        if (raw&OPTIONS) {
            if (!a.hold) a.hold=now;
            v->leaving=1+(int)((now-a.hold)/15000);
            if (now-a.hold>1500000) {close_menu();consume=true;}
        } else { a.hold=0;v->leaving=0; }
    } else if (v->native) {
        // Never let residual battle input dismiss the native scene,
        // disconnect the player or navigate the offline results menus.
        consume=true;
    } else if (press&CIRCLE) {
        if (page==ARENA_PICK || page==ARENA_CODE || page==ARENA_STATS) {
            screen(ARENA_HOME,"");
            v->cursor=page==ARENA_STATS ? 2 : (v->mode==4);
        }
        else close_menu();
    } else if (page==ARENA_HOME && v->connected) {
        if (press&(UP|LEFT)) v->cursor=(v->cursor+2)%3;
        if (press&(DOWN|RIGHT)) v->cursor=(v->cursor+1)%3;
        if (press&(X|SQUARE|TRI)) {
            if (v->cursor==2) screen(ARENA_STATS,"");
            else {
                v->mode=v->cursor ? 4 : 2;
                v->action=press&TRI ? 2 : press&SQUARE ? 1 : 0;
                v->code[0]=0;
                screen(v->action==2 ? ARENA_CODE : ARENA_PICK,"");
            }
        }
    } else if (page==ARENA_CODE) {
        if (press&(UP|RIGHT)) v->cursor=(v->cursor+1)%10;
        if (press&(DOWN|LEFT)) v->cursor=(v->cursor+9)%10;
        size_t n=strlen(v->code);
        if ((press&SQUARE) && n) v->code[n-1]=0;
        if ((press&X) && n<6) {
            v->code[n]='0'+v->cursor;v->code[n+1]=0;v->cursor=0;
            if (n==5) screen(ARENA_PICK,"");
        }
    } else if (page==ARENA_PICK) {
        int dx=!!(press&RIGHT)-!!(press&LEFT);
        int dy=!!(press&DOWN)-!!(press&UP);
        if (dx || dy) v->pick=portrait_step(v->pick,dx,dx?0:dy);
        if (press&SQUARE) {
            if (v->pick==ZELDA_ID) v->pick=SHEIK_ID;
            else if (v->pick==SHEIK_ID) v->pick=ZELDA_ID;
        }
        if (press&X) play();
    } else if (page==ARENA_LOBBY) {
        if (press&(LEFT|RIGHT)) v->cursor^=1;
        if (press&(UP|DOWN)) v->cursor^=2;
        if (press&X) queue("VOTE %d",v->cursor);
        if (v->mode==4 && (press&SQUARE)) queue("TEAM %d",1-v->seat%2);
    }
    pthread_mutex_unlock(&mutex);
    return consume;
}
bool arena_active(void) { return visible; }

void arena_snapshot(ArenaView *v) {
    pthread_mutex_lock(&mutex);
    *v=a.ui;v->available=available;
    uint64_t now=micros();
    v->seconds=a.deadline>now ? (int)((a.deadline-now+999999)/1000000) : 0;
    pthread_mutex_unlock(&mutex);
}

void arena_pad(uint64_t pad) {local_pad=pad;}

void arena_shutdown(void) {
    pthread_mutex_lock(&mutex);
    close_menu();
    pthread_mutex_unlock(&mutex);
    if (a.started) pthread_join(a.thread,NULL);
    a.started=false;
}

bool arena_wait_at_menu(bool can_wait,bool main_menu,ArenaPlan *plan) {
    available=can_wait && main_menu;
    if (!can_wait || !visible) return false;
    pthread_mutex_lock(&mutex);
    while (!a.closing && !a.pending && a.ui.screen!=ARENA_CLOSED)
        pthread_cond_wait(&changed,&mutex);
    bool take=a.pending && !a.closing && a.ui.screen==ARENA_LOAD && !a.launched;
    a.pending=false;
    if (take) {
        *plan=a.plan;
        a.launched=true;
        available=false;
    }
    pthread_mutex_unlock(&mutex);
    return take;
}

void arena_returned(void) {
    pthread_mutex_lock(&mutex);
    a.launched=false;
    a.ui.native=0;
    pthread_mutex_unlock(&mutex);
}
static bool wait_ready(bool init,unsigned tick) {
    // Both transport failure and the relay's watchdog can wake the game.
    while (!a.done && !a.closing && !(init ? a.go : a.next>tick))
        pthread_cond_wait(&changed,&mutex);
    return !a.done && !a.closing;
}
bool arena_ready(void) {
    pthread_mutex_lock(&mutex);
    while (a.tie_pending && !a.done && !a.closing) pthread_cond_wait(&changed,&mutex);
    if (!a.done && !a.closing) queue("READY");
    bool ok=wait_ready(true,0);
    pthread_mutex_unlock(&mutex);
    return ok;
}
bool arena_exchange(unsigned tick,uint32_t digest,uint64_t pads[4]) {
    pthread_mutex_lock(&mutex);
    bool ok=!a.done && !a.closing;
    if (ok) {
        queue("I %u %016llx %08x",tick,(unsigned long long)local_pad,digest);
        if (tick<ARENA_DELAY) memset(pads,0,4*sizeof *pads);
        else if ((ok=wait_ready(false,tick-ARENA_DELAY))) {
            Frame *f=&a.frames[(tick-ARENA_DELAY)%RING];
            if (f->n!=tick-ARENA_DELAY) {failed("Input sequence lost.");ok=false;}
            else memcpy(pads,f->pad,sizeof f->pad);
        }
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}
static void report_round(unsigned ticks,unsigned winner,unsigned mask,const unsigned falls[4],const unsigned kos[4]) {
    char text[96];
    int at=winner==2 ? snprintf(text,sizeof text,"TIE %u",ticks)
                     : snprintf(text,sizeof text,"END %u %u",ticks,winner);
    for (int k=0;k<2;k++) for (unsigned i=0;i<a.plan.size;i++)
        at+=snprintf(text+at,sizeof text-(size_t)at," %u",k?kos[i]:falls[i]);
    pthread_mutex_lock(&mutex);
    if (!a.done && !a.closing && !a.tie_pending && a.ui.screen==ARENA_PLAY) {
        a.tie_pending=winner==2;
        if (a.tie_pending) snprintf(text+at,sizeof text-(size_t)at," %u",mask);
        screen(ARENA_LOAD,a.tie_pending?"Sudden Death":"Confirming the result...");
        a.expected=(int)winner;
        a.ui.native=a.tie_pending ? 3 : 1;
        queue("%s",text);
    }
    pthread_mutex_unlock(&mutex);
}
void arena_end(unsigned ticks,unsigned winner,const unsigned falls[4],const unsigned kos[4]) {
    report_round(ticks,winner,0,falls,kos);
}
void arena_tie(unsigned ticks,unsigned mask,const unsigned falls[4],const unsigned kos[4]) {
    report_round(ticks,2,mask,falls,kos);
}
// Only a result acknowledged by the relay can enter the victory scene.
// A new lobby, cancellation or disconnect always ends the presentation.
bool arena_presentation(int phase) {
    pthread_mutex_lock(&mutex);
    if (!phase || a.closing || (phase==2 && a.ui.screen!=ARENA_RESULT)) a.ui.native=0;
    else if (a.ui.native) a.ui.native=phase;
    bool playing=a.ui.native!=0;
    pthread_mutex_unlock(&mutex);
    return playing;
}
void arena_failure(const char *why) {
    pthread_mutex_lock(&mutex);failed(why);pthread_mutex_unlock(&mutex);
}
#endif
