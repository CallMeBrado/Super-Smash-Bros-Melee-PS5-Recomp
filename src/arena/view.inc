/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "arena.h"
#include "roster.h"
#include "paint.inc"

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


static const char *ruleset(const ArenaView *v)
{
    return v->mode==2 ? "1v1  Singles" : "2v2  Doubles";
}

static void wireframe(Canvas c,const ArenaView *v,const char *title)
{
    /* Stepped frame, folded title tab and bottom rail. */
    for (int j=0;j<857;j++) {
        int y=101+j;
        int block=j<42 ? 42-j:j>814 ? j-814:0;
        int trim=block*block/74;
        int x=102+trim;
        uint32_t tone=mix_color(0xff4757a4,0xff90d8ff,j<25?150:40);
        for (int side=0;side<2;side++) {
            int left=side?WIDTH-x-26:x;
            if (j<63 && !side) continue;
            fill(c,left,y,26,1,tone);
            fill(c,left+2,y,22,1,0xff192755);
            fill(c,left+6,y,13,1,0xff233574);
        }
    }
    for (int i=0;i<4;i++) {
        int stripe=i==0?0:i==1?3:i==2?7:12;
        uint32_t color=i==0?0xff8398de:i==1?0xff192755:i==2?0xff2c478b:0xff1e2c63;
        int h=26-2*stripe;
        fill(c,124,164+stripe,527,h,color);
        fill(c,700,101+stripe,1096,h,color);
        for (int j=0;j<64;j++) fill(c,634+j,164-j+stripe,79,h,color);
        fill(c,124,932+stripe,1672,h,color);
    }
    for (int j=0;j<89;j++) {
        int x=690-j*3/4;
        fill(c,x,101+j,144,1,0xff718dda);
        if (j>2 && j<86)
            for (int k=0;k<3;k++) fill(c,x+5+k*46,101+j,42,1,mix_color(0xff203176,0xff122255,2*j));
    }
    headline(c,372,147,76,455,42,white,0xffa2badb,title);
    char s[48];
    if (v->connected) {
        snprintf(s,sizeof s,"%d online",v->online);
        int x=1715-ui_label_width(34,s);
        for (int i=0;i<3;i++) fill(c,x-62+i*15,84-i*10,10,10+i*10,0xff78ffbe);
        display_line(c,x,93,34,12,white,mist,s);
    }
}

static void mode_bar(Canvas c,int x,int y,int w,int h,const char *name,bool hot)
{
    int r=h/2,cy=y+r,cx=x+w-r;
    for (int j=-r-10;j<=r+10;j++) {
        int a=ps_abs(j);
        int cut=ps_abs(j-r/3)*4/7;
        int left=x+cut;
        int offset=r-a;
        if (offset<0) continue;
        uint32_t goldedge=mix_color(0xffa15c12,0xffffea76,offset*24);
        uint32_t face=hot?mix_color(0xffffe64a,0xffffb800,(j+r)*240/h):0xff080916;
        if (!hot && j<-5) face=mix_color(0xff111125,0xff262332,-j*2);
        int ledge=hot?4:8;
        fill(c,left+3,cy+j+7,cx-left+4,1,black_ink);
        fill(c,left,cy+j,cx-left+2,1,offset<2?0xff704514:goldedge);
        if (offset>=ledge) fill(c,left+ledge,cy+j,cx-left-ledge+4,1,face);
    }
    disc(c,cx,cy,r,0xffffe477,0xff915015);
    disc(c,cx,cy,r-6,hot?0xfffff3a8:0xff110f1b,hot?0xffffb600:0xff100d16);
    if (hot) {
        disc(c,cx,cy,r-11,white,0xfffff295);
        disc(c,cx,cy,r-15,0xfff5c01c,0xffffe95a);
    }
    /* The game's round P emblem caps the mode bars. */
    int a=r*54/100;
    disc(c,cx+4,cy-a/4,a,hot?0xfffff8bb:0xffdc9f34,hot?0xffffee81:0xff886024);
    disc(c,cx+5,cy-a/4,a/2,hot?0xffdfa20e:0xff101020,hot?0xffdfa20e:0xff101020);
    fill(c,cx+4-a,cy-a/4,a/2,r+2,hot?0xfffff7bb:0xffad762a);
    int font=h*51/100;
    int mid=x+w/2-14;
    if (!hot) headline(c,mid,cy+font*3/8,font,w-150,8,0xffffe18b,0xffe89929,name);
    else display_line(c,mid-ui_label_width(font,name)/2,cy+font*3/8,font,8,black_ink,black_ink,name);
}

static void xp_bar(Canvas c,int x,int y,int w,unsigned xp)
{
    fill(c,x-3,y-3,w+6,24,0xff8291ba);
    fill(c,x-1,y-1,w+2,20,black_ink);
    int end=(int)(xp%100)*w/100;
    fill(c,x,y,end,8,0xfffff89e);
    fill(c,x,y+8,end,10,0xffed9223);
    for (int i=1;i<10;i++) fill(c,x+i*w/10,y,3,18,black_ink);
}

static void profile(Canvas c,int x,int y,const ArenaView *v)
{
    char s[72];
    metal(c,x,y,480,624,26,0xff7785c6);
    player_panel(c,x+68,y+8,344,399,0,v->pick);
    metal(c,x+14,y+370,452,83,13,0xffbcc9de);
    headline(c,x+240,y+426,45,404,15,white,0xffccd9f8,v->name);
    snprintf(s,sizeof s,"Lv. %u",v->stats.xp/100+1);
    headline(c,x+120,y+517,43,178,16,0xffffffbc,gold,s);
    snprintf(s,sizeof s,"%u XP",v->stats.xp);
    lettering(c,x+350,y+514,32,194,white,s);
    xp_bar(c,x+43,y+546,394,v->stats.xp);
    snprintf(s,sizeof s,"%u wins     %u losses",v->stats.wins,v->stats.losses);
    lettering(c,x+240,y+604,27,429,mist,s);
}

static void mode_menu(Canvas c,const ArenaView *v)
{
    bool stats=v->screen==ARENA_STATS;
    wireframe(c,v,stats?"My Stats":"Online Play");
    profile(c,1194,231,v);
    if (stats) {
        const char *keys[]={"Wins","Losses","KOs","Falls","Singles","Doubles","Draws","Forfeits"};
        const ArenaStats *a=&v->stats;
        const unsigned values[]={a->wins,a->losses,a->kos,a->falls,a->singles,a->doubles,a->draws,a->forfeits};
        char s[48];
        for (int i=0;i<8;i++) {
            int x=205+(i%2)*475,y=246+119*(i/2);
            metal(c,x,y,447,96,17,0xff6889cf);
            display_line(c,x+36,y+61,33,15,white,mist,keys[i]);
            snprintf(s,sizeof s,"%u",values[i]);
            headline(c,x+337,y+66,45,161,8,0xfffffaba,gold,s);
        }
        if (a->losses) snprintf(s,sizeof s,"%.2f",(double)a->wins/a->losses);
        else strcpy(s,"--");
        metal(c,205,722,922,120,22,0xffd5b149);
        headline(c,446,798,48,414,18,white,mist,"W/L Ratio");
        headline(c,914,803,59,343,18,0xfffff9ac,gold,s);
        HINTS({PS_CIRCLE,"Back"});
        return;
    }
    static const char *modes[]={"1v1  Singles","2v2  Doubles","My Stats"};
    for (int i=0;i<3;i++) {
        bool hot=v->cursor==i;
        mode_bar(c,184+(i-1)*(i-1)*55+(hot?45:0),274+147*i,789,115,modes[i],hot);
    }
    char s[96];
    if (v->cursor==2) snprintf(s,sizeof s,"View your online record.");
    else snprintf(s,sizeof s,"%s",v->cursor?"Two teams of two. One fighter per console.":"A head-to-head match for two fighters.");
    lettering(c,642,776,33,848,white,s);
    if (v->cursor!=2) {
        for (int i=0;i<3;i++) stock(c,v->pick,302+45*i,805,44);
        lettering(c,717,840,31,520,gold,"3 stocks     /     5 min     /     No items");
        HINTS({PS_X,"Quick Match"},{PS_SQUARE,"Host Room"},{PS_TRI,"Join Room"},{PS_CIRCLE,"Back"});
    } else HINTS({PS_X,"Select"},{PS_CIRCLE,"Back"});
}

static void title_rail(Canvas c,const char *title,const char *details)
{
    for (int j=0;j<154;j++) {
        int edge=ps_min(615,611-(j-81)*4/5);
        fill(c,0,j,edge,1,mix_color(0xffa5afbb,0xff687688,j*256/154));
        fill(c,edge,j,WIDTH-edge,1,mix_color(0xff111524,0xff29364b,j*256/154));
        if (j>69) fill(c,WIDTH-221-(j-69),j,300,1,0xff10111a);
    }
    fill(c,0,154,WIDTH,4,mist);
    fill(c,WIDTH-307,151,307,7,gold);
    display_line(c,93,119,72,29,0xff07080b,0xff151722,title);
    headline(c,1104,119,44,820,13,white,mist,details);
    ps_icon(c,1711,113,25,PS_CIRCLE);
    headline(c,1805,126,30,112,19,gold,gold,"BACK");
}

static void selection(Canvas c,int x,int y,int w,int h)
{
    for (int i=8;i>=1;i--) {
        uint32_t color=i==8?black_ink:i>5?0xffff9b11:i>2?gold:white;
        fill(c,x-i,y-i,w+2*i,1,color);
        fill(c,x-i,y+h+i-1,w+2*i,1,color);
        fill(c,x-i,y-i,1,h+2*i,color);
        fill(c,x+w+i-1,y-i,1,h+2*i,color);
    }
}

static void pick_fighter(Canvas c,const ArenaView *v)
{
    char text[72];
    snprintf(text,sizeof text,"%s    /    %s",ruleset(v),v->action==0?"Quick Match":v->action==1?"Host Room":"Join Room");
    title_rail(c,"MELEE",text);
    int sel=portrait_index(v->pick),sx=0,sy=0;
    for (int i=0;i<COUNT(portrait_ids);i++) {
        int x=246+160*(i%9+(i>=18)),y=189+i/9*139,id=portrait_ids[i];
        if (!picture_blit(c,arena_portrait_icon,id,x,y,148,129)) {
            metal(c,x,y,148,129,6,0xff85879a);
            lettering(c,x+74,y+76,25,134,mist,arena_character(id));
        }
        if (i==sel) {sx=x;sy=y;}
    }
    selection(c,sx,sy,148,129);
    sx+=13; sy+=11;
    disc(c,sx+4,sy+2,29,black_ink,black_ink);
    disc(c,sx+4,sy+2,26,white,gold);
    disc(c,sx+4,sy+2,22,0xffff6565,0xffb8000c);
    lettering(c,sx+4,sy+10,22,38,white,"P1");
    fill(c,0,909,WIDTH,171,0xff424b5c);
    fill(c,0,907,WIDTH,3,0xff8d9aab);
    player_panel(c,314,633,300,300,0,v->pick);
    metal(c,316,867,296,60,7,0xffabb6d4);
    headline(c,464,909,35,257,10,white,mist,arena_character(v->pick));
    slat(c,665,658,940,99,30,0xffec3632,0xffbd0203);
    slat(c,645,666,980,83,28,0xff04050e,0xff131424);
    headline(c,1135,730,64,876,34,0xfffff6a3,0xffff8a00,"READY TO FIGHT");
    headline(c,1135,824,44,807,12,white,mist,v->name);
    for (int i=0;i<3;i++) stock(c,v->pick,797+49*i,846,46);
    lettering(c,1185,879,30,475,mist,"3 stocks     /     5 min     /     No items");
    const char *confirm=v->action==0?"Find Match":v->action==1?"Create Room":"Join Room";
    if (v->pick==ZELDA_ID || v->pick==SHEIK_ID)
        HINTS({PS_DPAD,"Move"},{PS_SQUARE,v->pick==SHEIK_ID?"Zelda":"Sheik"},{PS_X,confirm},{PS_CIRCLE,"Back"});
    else HINTS({PS_DPAD,"Move"},{PS_X,confirm},{PS_CIRCLE,"Back"});
}

static void room_code(Canvas c,const ArenaView *v)
{
    wireframe(c,v,"Join Room");
    headline(c,960,324,64,1440,16,white,mist,"Enter the room code");
    int entered=(int)strlen(v->code);
    for (int i=0;i<6;i++) {
        int x=406+187*i;
        bool active=i==entered;
        metal(c,x,407,169,220,20,active?gold:mist);
        char digit[2]={i<entered?v->code[i]:active?'0'+v->cursor:'-',0};
        if (active) {
            selection(c,x,407,169,220);
            for (int j=0;j<21;j++) {
                fill(c,x+84-j,358+j,j*2+1,1,gold);
                fill(c,x+84-j,676-j,j*2+1,1,gold);
            }
        }
        headline(c,x+84,568,137,137,6,active?0xfffff4af:white,active?gold:mist,digit);
    }
    headline(c,960,789,49,800,18,white,mist,ruleset(v));
    lettering(c,960,853,32,980,mist,"Choose the same mode as the room host.");
    HINTS({PS_DPAD,"Change Digit"},{PS_X,"Enter"},{PS_SQUARE,"Delete"},{PS_CIRCLE,"Back"});
}

static void record_text(char *s,size_t cap,const ArenaSeat *p)
{
    if (p->losses) snprintf(s,cap,"%dW   %dL    /    %.2f W/L",p->wins,p->losses,(double)p->wins/p->losses);
    else snprintf(s,cap,"%dW   0L    /    -- W/L",p->wins);
}

static void lobby_slot(Canvas c,const ArenaView *v,int i,int y)
{
    const ArenaSeat *p=&v->seats[i];
    bool blue=i%2,local=i==v->seat,empty=!p->name[0];
    uint32_t col=blue ? 0xff77bdff:0xffff7672;
    char s[96];
    metal(c,98,y,776,153,13,empty?0xff615e7b:col);
    slat(c,110,y+9,140,135,6,blue?0xff194ba1:0xffb02730,0xff141329);
    if (!empty) {
        picture_blit(c,arena_portrait,p->fighter,129,y+12,96,132);
        if (p->fighter==SHEIK_ID) stock(c,p->fighter,181,y+84,56);
    } else headline(c,179,y+104,84,105,20,mist,0xff66587e,"?");
    snprintf(s,sizeof s,v->mode==4?"%s  P%d":"%sP%d",v->mode==4?(blue?"BLUE":"RED"):"",i+1);
    display_line(c,272,y+43,26,16,white,col,s);
    if (local) display_line(c,454,y+43,26,15,0xfffffad3,gold,"YOU");
    if (empty) {
        display_line(c,272,y+105,34,13,0xffabb4d5,0xff858fb7,"Waiting for player...");
        return;
    }
    snprintf(s,sizeof s,"Lv. %d",p->level);
    lettering(c,756,y+46,29,168,gold,s);
    int name_size=39;
    while (name_size>14 && ui_label_width(name_size,p->name)>558) --name_size;
    display_line(c,269,y+91,name_size,7,white,0xffe4edff,p->name);
    record_text(s,sizeof s,p);
    lettering(c,440,y+129,24,350,mist,s);
    lettering(c,741,y+129,23,203,col,arena_character(p->fighter));
}

static void vote_room(Canvas c,const ArenaView *v)
{
    char s[80];
    metal(c,77,64,1766,128,20,0xff9987c2);
    if (strcmp(v->code,"-")) snprintf(s,sizeof s,"Room   %s",v->code);
    else strcpy(s,"Quick Match");
    headline(c,424,152,63,634,19,0xfffffcbb,gold,s);
    headline(c,996,149,49,462,13,white,mist,ruleset(v));
    snprintf(s,sizeof s,"%d / %d Fighters",v->count,v->mode);
    lettering(c,1556,141,38,423,white,s);
    for (int i=0;i<v->mode;i++) lobby_slot(c,v,i,252+(4-v->mode)*87+i*171);
    headline(c,1158,272,49,502,36,white,mist,"STAGE SELECT");
    if (v->seconds) snprintf(s,sizeof s,"%d sec",v->seconds);
    else strcpy(s,"Cast your vote");
    lettering(c,1641,265,32,350,gold,s);
    for (int i=0;i<4;i++) {
        int x=939+(i%2)*454,y=316+(i/2)*309;
        metal(c,x,y,420,276,10,i==v->cursor?gold:0xff8f8cbb);
        int stage=v->stages[i];
        picture_blit(c,arena_stage_image,stage,x+12,y+12,396,197);
        /* The original stage pictures have a tall aspect. Overlay the
         * lower edge with the label rail and the top with voter tokens. */
        int votes=0;
        for (int p=0;p<v->mode;p++) if (v->seats[p].name[0] && v->seats[p].vote==i) {
            int cx=x+40+votes*56;
            disc(c,cx,y+39,27,p==v->seat?gold:white,black_ink);
            disc(c,cx,y+39,23,p%2?0xff487adf:0xffee4544,black_ink);
            stock(c,v->seats[p].fighter,cx-20,y+19,40);
            votes++;
        }
        if (v->seats[v->seat].vote==i) {
            slat(c,x+258,y+13,150,45,10,0xffffed87,0xffffba13);
            display_line(c,x+279,y+44,24,14,black_ink,black_ink,"VOTED");
        }
        fill(c,x+10,y+209,400,57,0xff070918);
        headline(c,x+210,y+250,33,380,10,white,i==v->cursor?gold:mist,arena_stage(stage));
        if (i==v->cursor) selection(c,x,y,420,276);
    }
    bool can_swap=false;
    for (int i=1-v->seat%2;i<v->mode;i+=2) if (!v->seats[i].name[0]) can_swap=true;
    if (v->mode==4 && can_swap)
        HINTS({PS_DPAD,"Move"},{PS_X,"Vote"},{PS_SQUARE,"Switch Team"},{PS_CIRCLE,"Leave"});
    else HINTS({PS_DPAD,"Move"},{PS_X,"Vote"},{PS_CIRCLE,"Leave"});
}

static void results(Canvas c,const ArenaView *v)
{
    const char *title=v->winner==2?"DRAW":v->winner==v->seat%2?"VICTORY":"DEFEAT";
    char text[120];
    headline(c,960,159,117,1200,28,0xfffffcd3,gold,title);
    snprintf(text,sizeof text,"%s     /     %s     /     %s",ruleset(v),arena_stage(v->stage),v->notice);
    lettering(c,960,220,33,1592,mist,text);
    int step=v->mode==2 ? 516:440;
    for (int i=0;i<v->mode;i++) {
        const ArenaSeat *p=&v->seats[i];
        int mid=960+step*i-step*(v->mode-1)/2;
        bool win=v->winner==i%2;
        player_panel(c,mid-194,275,388,408,i,p->fighter);
        if (win) selection(c,mid-194,275,388,408);
        slat(c,mid-194,259,175,56,13,i%2?0xff537aee:0xffdc4247,black_ink);
        snprintf(text,sizeof text,"P%d%s",i+1,i==v->seat?"  YOU":"");
        lettering(c,mid-110,298,30,137,white,text);
        if (win) headline(c,mid+109,329,45,133,22,white,gold,"1st");
        metal(c,mid-206,632,412,135,16,win?gold:mist);
        headline(c,mid,689,40,360,8,white,win?gold:mist,p->name);
        record_text(text,sizeof text,p);
        lettering(c,mid,737,26,357,white,text);
    }
    snprintf(text,sizeof text,"Lv. %u     /     %u XP     /     %u wins     /     %u losses",
        v->stats.xp/100+1,v->stats.xp,v->stats.wins,v->stats.losses);
    headline(c,960,842,42,1500,13,white,gold,text);
    lettering(c,960,906,29,1400,mist,"Returning to your room for the next vote...");
    HINTS({PS_CIRCLE,"Leave"});
}

// Preserve every pixel of the guest's original 4:3 results viewport.
// Each side rail is a separate scissor and never covers the winner or table.
static void victory_records(Canvas c,const ArenaView *v,UiPanels *panels)
{
    for (int side=0;side<2;side++) {
        int x=side ? WIDTH-232 : 8, height=v->mode==4 ? 492:228;
        int top=(HEIGHT-height)/2;
        fill(c,x,top,224,height,0xff000000);
        panels->rects[panels->count++]=(UiRect){x,top,224,height};
        for (int i=side;i<v->mode;i+=2) {
            const ArenaSeat *p=&v->seats[i];
            if (!p->name[0]) continue;
            char label_text[68];
            int mid=x+112,y=top+(i/2)*264;
            bool self=i==v->seat;
            uint32_t accent=side?0xff73b5ff:0xffff817a;
            slat(c,x+16,y+5,192,45,12,side?0xff215ab2:0xffbb353a,black_ink);
            snprintf(label_text,sizeof label_text,"P%d%s",i+1,self?"   YOU":"");
            headline(c,mid,y+39,31,152,18,white,accent,label_text);
            int fit=0;
            while (p->name[fit] && fit<14) ++fit;
            snprintf(label_text,sizeof label_text,"%.*s%s",fit,p->name,p->name[fit]?"..":"");
            lettering(c,mid,y+87,30,192,white,label_text);
            snprintf(label_text,sizeof label_text,"Lv. %d",p->level);
            lettering(c,mid,y+125,26,184,accent,label_text);
            if (p->losses) snprintf(label_text,sizeof label_text,"%.2f W/L",(double)p->wins/p->losses);
            else snprintf(label_text,sizeof label_text,"%dW  0L",p->wins);
            lettering(c,mid,y+164,23,188,mist,label_text);
            if (self) {
                snprintf(label_text,sizeof label_text,"+%u XP",v->gained);
                headline(c,mid,y+206,30,186,14,white,gold,label_text);
            }
        }
    }
}

static void intermission(Canvas c,const ArenaView *v)
{
    bool error=v->screen==ARENA_ERROR,loading=v->screen==ARENA_LOAD;
    wireframe(c,v,error?"Online Play":loading?"Melee":"Matchmaking");
    if (loading && v->stage) {
        metal(c,640,213,640,369,9,0xffafc8ff);
        picture_blit(c,arena_stage_image,v->stage,652,225,616,345);
        headline(c,960,666,59,1298,16,white,mist,arena_stage(v->stage));
    } else if (!error) {
        player_panel(c,817,247,286,350,0,v->pick);
        headline(c,960,670,52,980,12,white,mist,ruleset(v));
    }
    int y=error?564:797;
    metal(c,231,y-96,1458,143,30,error?0xffc64549:0xff6889cf);
    headline(c,960,y,54,1329,15,0xfffff8b5,gold,v->notice);
    HINTS({PS_CIRCLE,error?"Back":"Cancel"});
}

static UiRect arena_badge(Canvas c,const ArenaView *v)
{
    if (v->screen==ARENA_CLOSED) {
        if (!v->available) return (UiRect){0};
        fill(c,64,949,349,82,0);
        metal(c,67,952,343,74,17,0xfff2c555);
        ps_icon(c,120,989,28,PS_TRI);
        headline(c,268,1003,37,228,16,0xfffff7c4,gold,"Online Play");
        return (UiRect){64,949,349,82};
    }
    int x=43,y=60;
    fill(c,x-3,y-3,377,68,0);
    char s[60];
    snprintf(s,sizeof s,"P%d%s",v->seat+1,v->mode==4 ? (v->seat%2?"  BLUE":"  RED"):"");
    metal(c,x,y,371,60,12,v->seat%2?0xff77afff:0xffff7777);
    lettering(c,x+82,y+39,24,123,v->seat%2?0xff89bfff:0xffff7979,s);
    ps_icon(c,x+169,y+30,18,PS_OPTIONS);
    lettering(c,x+272,y+38,22,168,mist,v->leaving?"Leaving...":"Hold to leave");
    if (v->leaving) fill(c,x+21,y+51,ps_min(100,v->leaving)*328/100,5,gold);
    return (UiRect){x-3,y-3,377,68};
}

/* The moving glint lives entirely on an existing metal or gold edge.
 * Restore that strip before moving, without rerasterizing the page. */
static void gleam(Canvas c,const ArenaView *v,bool reset)
{
    static uint32_t strip[800*7];
    int x,y,w;
    if (v->screen==ARENA_HOME && v->connected) {
        x=184+(v->cursor-1)*(v->cursor-1)*55+45+51;
        y=274+147*v->cursor+2;
        w=667;
    } else if (v->screen==ARENA_PICK) {
        int slot=portrait_index(v->pick);
        x=246+160*(slot%9+(slot>=18)); y=182+slot/9*139; w=148;
    } else if (v->screen==ARENA_LOBBY) {
        x=939+(v->cursor%2)*454; y=309+(v->cursor/2)*309; w=420;
    } else if (v->screen==ARENA_CODE) {
        x=406+187*(int)strlen(v->code); y=400; w=169;
    } else return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    unsigned ms=(unsigned)(t.tv_sec%2)*1000+(unsigned)t.tv_nsec/1000000;
    int at=(int)ms*(w+320)/2000-160;
    for (int j=0;j<7;j++) {
        uint32_t *row=c.p+c.stride*(y+j)+x;
        if (reset) memcpy(strip+800*j,row,w*4);
        else memcpy(row,strip+800*j,w*4);
        for (int i=ps_max(0,at-115);i<ps_min(w,at+115);i++) {
            int a=ps_max(0,250-ps_abs(at-i)*2-ps_abs(j-3)*29);
            row[i]=mix_color(row[i],white,a);
        }
    }
}

static UiRect arena_draw(Canvas c,const ArenaView *v)
{
    /* The port owns the same staging surface for the whole session. The
     * game itself is rendered into GL, so a static page needs no repaint. */
    static ArenaView prior;
    static uint32_t *surface;
    static uint64_t show_until;
    if (v->native) {
        surface=NULL;
        show_until=0;
        return (UiRect){0};
    }
    if (v->screen==ARENA_PLAY) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        uint64_t now=(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
        if (!show_until) show_until=now+4500;
        if (now>show_until && !v->leaving) return (UiRect){0};
    } else show_until=0;
    if (v->screen==ARENA_CLOSED || v->screen==ARENA_PLAY) {
        surface=NULL;
        return arena_badge(c,v);
    }
    UiRect page={0,0,WIDTH,HEIGHT};
    if (surface==c.p && !memcmp(&prior,v,sizeof prior)) {
        gleam(c,v,false);
        return page;
    }
    surface=c.p;
    prior=*v;
    backdrop(c,v->screen==ARENA_PICK ? STEEL :
             v->screen==ARENA_LOBBY || v->screen==ARENA_RESULT ? VIOLET : WORLD);
    if (v->screen==ARENA_HOME && v->connected) mode_menu(c,v);
    else if (v->screen==ARENA_STATS) mode_menu(c,v);
    else if (v->screen==ARENA_PICK) pick_fighter(c,v);
    else if (v->screen==ARENA_LOBBY) vote_room(c,v);
    else if (v->screen==ARENA_CODE) room_code(c,v);
    else if (v->screen==ARENA_RESULT) results(c,v);
    else intermission(c,v);
    gleam(c,v,true);
    return page;
}
#undef HINTS
