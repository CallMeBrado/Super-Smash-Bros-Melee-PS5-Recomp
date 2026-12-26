/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "arena.h"

static const char *arena_character(int i)
{
    static const char *names[]={"C. Falcon","DK","Fox","Mr. Game & Watch","Kirby","Bowser",
        "Link","Luigi","Mario","Marth","Mewtwo","Ness","Peach","Pikachu","Ice Climbers",
        "Jigglypuff","Samus","Yoshi","Zelda","Sheik","Falco","Young Link","Dr. Mario","Roy","Pichu","Ganondorf"};
    _Static_assert(COUNT(names)==ARENA_ROSTER,"Melee roster mismatch");
    return i>=0 && i<ARENA_ROSTER ? names[i] : "Choose fighter";
}

static const char *arena_stage(int id)
{
    switch (id) {
    case 2: return "Fountain of Dreams";
    case 3: return "Pokemon Stadium";
    case 8: return "Yoshi's Story";
    case 28: return "Dream Land";
    case 31: return "Battlefield";
    case 32: return "Final Destination";
    default: return "Stage vote";
    }
}

static UiRect arena_draw(Canvas c,const ArenaView *v)
{
    const uint32_t night=0xff0d1530, slate=0xff1a2b50, soft=0xffb0c6e6,
                   cyan=0xff62f1e5, red=0xffff8292, blue=0xff72b4ff;
    char text[160];
    if (v->screen==ARENA_CLOSED || v->screen==ARENA_PLAY) {
        bool live=v->screen==ARENA_PLAY;
        if (!live && !v->available) return (UiRect){0};
        int y=live ? 50 : 995;
        if (live) {
            snprintf(text,sizeof text,"P%d    %s%s",v->seat+1,
                     v->mode==4 ? (v->seat%2?"BLUE   ":"RED   ") : "",
                     v->leaving ? "Leaving match..." : "Hold Options to leave");
        } else snprintf(text,sizeof text,"Triangle     Online Play");
        fill(c,34,y,338,44,night);
        fill(c,34,y,5,44,live?(v->seat%2 ? blue:red):cyan);
        center(c,205,y+29,18,white,text);
        return (UiRect){34,y,338,44};
    }
    enum { X=400,Y=140,W=1120,H=800,L=450 };
    fill(c,X,Y,W,H,night);
    fill(c,X,Y,W,6,cyan);
    label(c,L,209,34,white,"Online Play");
    snprintf(text,sizeof text,"%d online",v->online);
    label(c,1470-ui_label_width(20,text),205,20,cyan,v->connected?text:"");
    fill(c,L,237,1020,2,slate);
    const char *hint="Circle    Back";
    if (v->screen==ARENA_HOME || v->screen==ARENA_STATS) {
        snprintf(text,sizeof text,"%.24s     Lv. %u",v->name,v->stats.xp/100+1);
        label(c,L,306,30,white,text);
        snprintf(text,sizeof text,"%u XP",v->stats.xp);
        label(c,1470-ui_label_width(24,text),306,24,cyan,text);
        fill(c,L,333,1020,8,slate);
        fill(c,L,333,(v->stats.xp%100)*1020/100,8,cyan);
        if (v->screen==ARENA_HOME) {
            const char *modes[]={"1v1","2v2","My Stats"};
            const char *sub[]={"One fighter per console","Two teams of two, four consoles","Wins, losses, KOs and level"};
            for (int i=0;i<3;i++) {
                int y=390+i*119;
                bool hot=v->cursor==i;
                rounded(c,L,y,1020,100,15,hot?action:slate);
                label(c,L+25,y+62,31,white,modes[i]);
                label(c,L+305,y+59,23,hot?white:soft,sub[i]);
            }
            center(c,960,805,21,soft,v->connected?"3 stocks    /    5 minutes    /    No items":v->notice);
            hint="Cross   Select      Square   Host      Triangle   Join by code      Circle   Close";
        } else {
            const char *keys[]={"Wins","Losses","KOs","Falls","Singles","Doubles","Draws","Forfeits"};
            const unsigned val[]={v->stats.wins,v->stats.losses,v->stats.kos,v->stats.falls,
                v->stats.singles,v->stats.doubles,v->stats.draws,v->stats.forfeits};
            for (int i=0;i<8;i++) {
                int x=L+520*(i%2),y=388+93*(i/2);
                rounded(c,x,y,500,80,13,slate);
                label(c,x+22,y+51,25,soft,keys[i]);
                snprintf(text,sizeof text,"%u",val[i]);
                label(c,x+473-ui_label_width(30,text),y+52,30,white,text);
            }
            if (v->stats.losses) snprintf(text,sizeof text,"W/L ratio   %.2f",(double)v->stats.wins/v->stats.losses);
            else snprintf(text,sizeof text,"W/L ratio   --");
            center(c,960,810,23,cyan,text);
        }
    } else if (v->screen==ARENA_PICK) {
        snprintf(text,sizeof text,"%s     /     %s",v->mode==2?"1v1":"2v2",
                 v->action==1?"Private room":v->action==2?"Join room":"Quick match");
        label(c,L,297,26,cyan,text);
        for (int i=0;i<ARENA_ROSTER;i++) {
            int x=L+(i%5)*206,y=332+(i/5)*80;
            rounded(c,x,y,196,68,12,v->pick==i?action:slate);
            center(c,x+98,y+42,i==3?17:21,white,arena_character(i));
        }
        hint="D-pad   Choose fighter      Cross   Confirm      Circle   Back";
    } else if (v->screen==ARENA_CODE) {
        center(c,960,363,35,white,"Enter the room code");
        for (unsigned i=0;i<6;i++) {
            int x=522+148*i;
            int n=(int)strlen(v->code);
            rounded(c,x,441,134,145,16,(int)i==n?action:slate);
            snprintf(text,sizeof text,"%c",(int)i<n?v->code[i]:(int)i==n?'0'+v->cursor:'-');
            center(c,x+67,535,57,white,text);
        }
        center(c,960,700,22,soft,"Select the same mode as the host.");
        hint="D-pad   Change digit      Cross   Enter      Square   Delete      Circle   Back";
    } else if (v->screen==ARENA_LOBBY || v->screen==ARENA_RESULT) {
        bool result=v->screen==ARENA_RESULT;
        if (result) {
            const char *title=v->winner==2?"Draw":v->winner==v->seat%2?"Victory":"Defeat";
            snprintf(text,sizeof text,"%s     /     %s",title,v->notice);
        } else if (strcmp(v->code,"-")) snprintf(text,sizeof text,"Private room    %s",v->code);
        else snprintf(text,sizeof text,"Quick match    /    %s",v->mode==2?"1v1":"2v2");
        label(c,L,296,31,white,text);
        if (!result && v->seconds) snprintf(text,sizeof text,"Vote ends in %ds",v->seconds);
        else snprintf(text,sizeof text,"%d / %d fighters",v->count,v->mode);
        label(c,1470-ui_label_width(23,text),294,23,cyan,text);
        int votes[4]={0};
        for (int i=0;i<v->mode;i++) {
            const ArenaSeat *s=&v->seats[i];
            int y=327+68*i;
            rounded(c,L,y,1020,60,10,slate);
            if (v->mode==4) snprintf(text,sizeof text,"%s %s",i%2?"Blue":"Red",i==v->seat?"YOU":"");
            else snprintf(text,sizeof text,"P%d %s",i+1,i==v->seat?"YOU":"");
            label(c,L+18,y+38,18,i%2?blue:red,text);
            if (!s->name[0]) {label(c,L+145,y+39,22,soft,"Waiting for a fighter...");continue;}
            snprintf(text,sizeof text,"%.15s",s->name);
            label(c,L+127,y+39,20,white,text);
            snprintf(text,sizeof text,"Lv. %d",s->level);
            label(c,L+427,y+39,20,cyan,text);
            label(c,L+559,y+39,19,soft,arena_character(s->fighter));
            if (s->losses) snprintf(text,sizeof text,"%dW %dL    %.2f W/L",s->wins,s->losses,(double)s->wins/s->losses);
            else snprintf(text,sizeof text,"%dW 0L    -- W/L",s->wins);
            label(c,1446-ui_label_width(18,text),y+39,18,white,text);
            if (s->vote>=0 && s->vote<4) ++votes[s->vote];
        }
        if (result) {
            snprintf(text,sizeof text,"Lv. %u      %u XP      %u wins     %u losses",v->stats.xp/100+1,
                     v->stats.xp,v->stats.wins,v->stats.losses);
            center(c,960,676,30,white,text);
            center(c,960,760,21,soft,strcmp(v->code,"-")?"Returning to the same private room...":"Returning to Online Play...");
            hint="Circle   Leave";
        } else {
            label(c,L,641,23,cyan,"Vote for a stage");
            for (int i=0;i<4;i++) {
                int x=L+(i%2)*520,y=661+78*(i/2);
                rounded(c,x,y,500,67,10,v->cursor==i?action:slate);
                snprintf(text,sizeof text,"%s%s",v->seats[v->seat].vote==i?"*  ":"",arena_stage(v->stages[i]));
                label(c,x+20,y+42,21,white,text);
                snprintf(text,sizeof text,"%d",votes[i]);
                center(c,x+458,y+43,24,white,text);
            }
            hint=v->mode==4?"Cross   Vote      Square   Switch team if open      Circle   Leave":"Cross   Vote      Circle   Leave";
        }
    } else {
        center(c,960,493,30,white,v->notice);
        if (v->screen==ARENA_LOAD) center(c,960,560,24,cyan,arena_stage(v->stage));
        hint="Circle   Close";
    }
    fill(c,L,848,1020,2,slate);
    center(c,960,902,21,soft,hint);
    return (UiRect){X,Y,W,H};
}
