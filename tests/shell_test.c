// SPDX-License-Identifier: GPL-3.0-or-later
// Mock the guest and setup service so the launcher can be tested without a disc.
#include "app.h"
#include "guest.h"
#include "setup.h"
#include "reports.h"
#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned frames, starts, stops, setups, packs, discards;
#ifdef MELEE_WIDESCREEN
enum { default_wide=1 };
#else
enum { default_wide=0 };
#endif
static int image_ready, pack_ready, fail_save, last_user;
static AppPad inputs[4];
static uint32_t screen[1080*1920];
static uint64_t now;
static const char *data_path;

int setup_valid_disc(const char *file)
{
    return image_ready && strncmp(file,data_path,strlen(data_path))==0;
}
void setup_discard_partial(const char *path) { assert(!strcmp(path,data_path)); ++discards; }
int setup_start(const char *path) { assert(!strcmp(path,data_path)); ++setups; return 1; }
int setup_start_pack(const char *path) { assert(!strcmp(path,data_path)); ++packs; return 1; }
void setup_poll(SetupStatus *out)
{
    *out=(SetupStatus){.complete=packs ? pack_ready : image_ready,.pack_only=packs!=0};
}
void setup_stop(void) {}
void setup_draw(uint32_t *dst,int stride,const SetupStatus *state)
{
    assert(stride==1920);
    dst[0]=state->pack_only ? 2 : 1;
}
int guest_boot(const char *image,const char *path,int height,int wide,int32_t user)
{
    assert(setup_valid_disc(image) && !strcmp(path,data_path));
    assert(wide==default_wide && height==480);
    ++starts; last_user=user;
    return fail_save ? GUEST_SAVE_FAILED : 1;
}
unsigned guest_texture_pack(const char *path,int enabled)
{
    assert(!strcmp(path,data_path) && enabled);
    return pack_ready ? 10 : 0;
}
void guest_shutdown(void) { ++stops; }
void guest_tuning(const Tuning *t) { assert(control_word(t)); }
unsigned guest_peak(void) { return 22; }
unsigned guest_retraces(void) { return frames; }
unsigned guest_presented(void) { return frames; }
unsigned guest_context(char *stage, size_t size) { if (size) *stage = 0; return 0; }
unsigned guest_midpoints(void) { return 0; }
int guest_options(int volume,int dead,int sensitivity,int wide,int af)
{
    assert(volume==100 && dead==15 && sensitivity==100 && wide==default_wide && af==1);
    return 8;
}
FrameLayout guest_update(const AppPad pads[4],uint32_t *dst,int stride,int aa,int sharp)
{
    assert(stride==1920 && !aa && !sharp);
    memcpy(inputs,pads,sizeof inputs);
    dst[0]=3;
    return FRAME_STANDARD;
}

enum { UP=16, DOWN=64, LEFT=128, L1=0x400, R1=0x800, BACK=0x2000, X=0x4000, TOUCH=0x100000 };
static void frame(unsigned buttons)
{
    AppPad p[4]={{buttons,128,128,128,128,0,0,1},{X,128,128,128,128,0,0,1}};
    now+=510000;
    app_frame(screen,1920,now,p);
}
static void press(unsigned key) { frame(key); frame(0); }
static void ui_press(Ui *u,unsigned bits)
{
    ui_input(u,bits,now+=510000);
    ui_input(u,0,now+=510000);
}

static void check_system_panel(Ui *ui)
{
    const int states[]={REPORTS_OFFLINE,REPORTS_FAILED,REPORTS_OFF,REPORTS_PENDING,REPORTS_DELIVERED};
    uint32_t previous[960];
    for (int i=0;i<5;i++) {
        ui->report_status=states[i];
        UiPanels out=ui_draw(ui,screen,1920,&(UiStats){0});
        assert(out.count==1);
        UiRect r=out.rects[0];
        // Both lines of System help must fit inside the row margins.
        for (int y=r.y+460;y<r.y+518;y++) {
            const uint32_t *line=screen+1920*y+r.x;
            for (int x=5;x<36;x++) assert(line[x]==line[5] && line[r.w-x-1]==line[5]);
        }
        // Delivery changes are visible and a disabled master hides stale status.
        const uint32_t *status=screen+1920*(r.y+475)+r.x;
        assert(r.w==960);
        if (i) assert((memcmp(status,previous,sizeof previous)!=0)==ui->anonymous_logs);
        memcpy(previous,status,sizeof previous);
    }
}

static void check_reports(const char *ini)
{
    Ui ui,saved;
    assert(remove(ini)==0);
    ui_init(&ui,ini);
    assert(ui.anonymous_logs);
    ui.open=1;
    ui_press(&ui,L1);
    // One reporting toggle, then notifications, textures, updates and Close.
    for (int i=0;i<6;i++) ui_press(&ui,DOWN);
    assert(ui.row==6);
    ui_press(&ui,DOWN);
    assert(ui.row==0);
    ui_press(&ui,DOWN); ui_press(&ui,DOWN);
    check_system_panel(&ui);
    ui_press(&ui,LEFT);
    ui_init(&saved,ini);
    assert(!ui.anonymous_logs && !saved.anonymous_logs);
    check_system_panel(&ui);
    ui_press(&ui,X);
    ui_init(&saved,ini);
    assert(ui.anonymous_logs && saved.anonymous_logs);
    char text[2048]={0};
    FILE *file=fopen(ini,"r");
    assert(file && fread(text,1,sizeof text-1,file) && feof(file) && !fclose(file));
    assert(strstr(text,"\nanonymous_logs = 1\n") && !strstr(text,"game_screenshots"));

    // A failed write cannot turn sharing on. Opt-outs apply immediately.
    char invalid[512];
    snprintf(invalid,sizeof invalid,"%s/settings.ini",ini);
    ui.ini_path=invalid;
    ui_press(&ui,X);
    assert(ui.save_failed && !ui.anonymous_logs);
    ui_press(&ui,X);
    assert(ui.save_failed && !ui.anonymous_logs);

    // The separate screenshot preference from older builds has no effect.
    static const struct { const char *data; int logs; } cases[]={
        {"anonymous_logs=1",1},
        {"anonymous_logs=0\n",0},
        {"render_height=480\n",0},
        {"anonymous_logs=2\n",0},
        {"anonymous_logs=1x\n",0},
        {"anonymous_logs=-1\n",0},
        {"anonymous_logs=0\nanonymous_logs=1\n",0},
        {"anonymous_logs=1\ngame_screenshots=0\n",1},
        {"game_screenshots=1\nanonymous_logs=0\n",0},
        {"game_screenshots=1\n",0},
    };
    for (size_t i=0;i<sizeof cases/sizeof cases[0];i++) {
        file=fopen(ini,"w");
        assert(file && fputs(cases[i].data,file)>=0 && fclose(file)==0);
        ui_init(&saved,ini);
        assert(saved.anonymous_logs==cases[i].logs);
    }
    // Neither an embedded NUL nor a truncated line may hide trailing bytes.
    for (int padding=0;padding<=200;padding+=200) {
        file=fopen(ini,"wb");
        assert(file && fprintf(file,"anonymous_logs=1\nvolume=50%*c!",padding,padding ? ' ' : 0)>0);
        assert(fclose(file)==0);
        ui_init(&saved,ini);
        assert(!saved.anonymous_logs);
    }
}

static unsigned painted(UiRect r)
{
    unsigned hash=2166136261u;
    for (int y=r.y;y<r.y+r.h;y++) for (int x=r.x;x<r.x+r.w;x++) hash=(hash^screen[1920*y+x])*16777619u;
    return hash;
}

static void check_notices(const char *ini)
{
    Ui ui,saved;
    remove(ini);
    ui_init(&ui,ini);
    assert(ui.notifications);
    ui.open=1;
    ui.show_debug=1;
    ui_press(&ui,L1);
    for (int i=0;i<3;i++) ui_press(&ui,DOWN);
    ui_press(&ui,X);
    ui_init(&saved,ini);
    assert(!ui.notifications && !saved.notifications && saved.anonymous_logs);
    ui_press(&ui,LEFT);
    ui_init(&saved,ini);
    assert(ui.notifications && saved.notifications);
    // Settings saved by an earlier build keep notifications on.
    FILE *f=fopen(ini,"w");
    assert(f && fputs("anonymous_logs=1\n",f)>=0 && !fclose(f));
    ui_init(&saved,ini);
    assert(saved.notifications);

    // The band sits clear of the menu and counters, at any text length.
    const UiStats stats={.gx_fps=60,.display_hz=60,.active_height=480};
    memset(ui.notice,'W',sizeof ui.notice-1);
    UiPanels out=ui_draw(&ui,screen,1920,&stats);
    assert(out.count==4);
    for (int i=0;i<4;i++) for (int j=0;j<i;j++) {
        UiRect a=out.rects[i],b=out.rects[j];
        assert(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y);
    }
    UiRect r=out.rects[1];
    for (int y=r.y+3;y<r.y+r.h-3;y++)
        for (int x=r.x+r.w-30;x<r.x+r.w-3;x++) assert(screen[1920*y+x]==screen[1920*(r.y+3)+x]);
    ui.notice[0]=0;
    assert(ui_draw(&ui,screen,1920,&stats).count==3);
}

static void check_updates(void)
{
    static ReportUpdate update;
    const UiStats stats={0};
    Ui ui;
    ui_init(&ui,NULL);
    ui.open=1;
    ui.show_fps=0;
    ui.update=&update;
    ui_press(&ui,L1);
    for (int i=0;i<5;i++) ui_press(&ui,DOWN);
    ui_press(&ui,X);
    assert(ui.updates_page && ui.check_update);
    ui.check_update=0;
    strcpy(update.latest,"1.2.3");
    unsigned seen[UPDATE_FAILED+1];
    for (int s=0;s<=UPDATE_FAILED;s++) {
        update.state=s;
        UiPanels out=ui_draw(&ui,screen,1920,&stats);
        assert(out.count==1);
        seen[s]=painted(out.rects[0]);
        for (int i=0;i<s;i++) assert(seen[i]!=seen[s]);
    }
    // Long notes scroll to the end and stop. Every line stays in the box.
    update.state=UPDATE_AVAILABLE;
    size_t n=0;
    for (int i=0;i<30;i++) n+=(size_t)snprintf(update.notes+n,sizeof update.notes-n,
        "- Item %d fixes a longer problem that needs more than a single line to describe in full\n",i);
    memset(update.notes+n,'W',sizeof update.notes-n-1);
    unsigned page=painted(ui_draw(&ui,screen,1920,&stats).rects[0]);
    for (int i=0;i<200;i++) {
        int before=ui.scroll;
        ui_press(&ui,DOWN);
        UiRect r=ui_draw(&ui,screen,1920,&stats).rects[0];
        for (int y=r.y+250;y<r.y+590;y++)
            for (int x=r.x+r.w-62;x<r.x+r.w-40;x++) assert(screen[1920*y+x]==0xfff7f8fa);
        unsigned next=painted(r);
        assert((ui.scroll!=before)==(next!=page));
        page=next;
    }
    assert(ui.scroll>30 && ui.scroll<150);
    int last=ui.scroll;
    ui_press(&ui,UP);
    assert(ui.scroll==last-1 && !ui.check_update);
    ui_press(&ui,X);
    assert(ui.check_update && !ui.scroll && ui.updates_page);
    ui_press(&ui,BACK);
    assert(ui.open && !ui.updates_page && ui.row==5);
    ui_press(&ui,BACK);
    assert(!ui.open);
}

int main(void)
{
    // A separate directory avoids touching a user's real settings.
    char tmp[]="build/ui-XXXXXX";
    data_path=mkdtemp(tmp);
    assert(data_path);
    app_init("empty",data_path,60);
    app_save_user(10);
    frame(0);
    assert(app_launch_ready() && setups==1 && !starts && screen[0]==1 && discards==1);
    image_ready=1;
    frame(X);
    assert(!app_launch_ready() && starts==1 && !inputs[0].buttons);
    frames=1;
    frame(0);
    assert(app_launch_ready() && screen[0]==3 && last_user==10);
    app_save_user(12);
    frame(TOUCH); frame(TOUCH); frame(TOUCH); frame(0);
    assert(!inputs[0].buttons && inputs[1].buttons==X);
    press(L1); press(DOWN); press(DOWN); press(DOWN); press(DOWN); press(X);
    assert(packs==1 && screen[0]==2);
    pack_ready=1;
    press(BACK); press(BACK);
    frame(X);
    assert(screen[0]==3 && inputs[0].buttons==X);
    app_shutdown();
    assert(stops==1);

    app_init("empty",data_path,60);
    app_save_user(11);
    frame(0);
    assert(last_user==11 && starts==2 && setups==1 && app_target_fps()==60);
    app_shutdown();
    fail_save=1;
    app_init("empty",data_path,60);
    frame(0);
    assert(app_launch_ready() && starts==3 && screen[0]==0);
    app_shutdown();
    assert(stops==2);
    app_init("empty",data_path,60);
    app_save_user(-1);
    frame(0);
    assert(starts==3 && app_launch_ready() && screen[0]==0);
    app_shutdown();

    char ini[256],log[256];
    snprintf(ini,sizeof ini,"%s/port-settings.ini",data_path);
    snprintf(log,sizeof log,"%s/boot.log",data_path);
    Ui ui;
    ui_init(&ui,ini);
    assert(ui.hd_textures && ui.render_height==480 && ui.target_fps==60);
    ui.open=1;
    ui_press(&ui,DOWN); ui_press(&ui,LEFT);
    assert(ui.render_height==2160);
    assert(ui.widescreen==default_wide);
#ifdef MELEE_WIDESCREEN
    ui_press(&ui,DOWN);
    ui_press(&ui,X);
    assert(!ui.widescreen);
    Ui restored;
    ui_init(&restored,ini);
    assert(!restored.widescreen && restored.render_height==2160);
    ui_press(&ui,LEFT);
    ui_init(&restored,ini);
    assert(restored.widescreen && restored.render_height==2160);
#ifdef MELEE_INTERPOLATION
    assert(!restored.interpolation);
    ui_press(&ui,DOWN);
    ui_press(&ui,X);
    ui_init(&restored,ini);
    assert(restored.interpolation && restored.target_fps==120);
    // Read the same saved settings at two actual refresh rates.
    app_init("empty",data_path,60);
    assert(!app_interpolation() && app_target_fps()==120);
    app_shutdown();
    app_init("empty",data_path,120);
    assert(app_interpolation() && app_target_fps()==120);
    app_shutdown();
    ui_press(&ui,LEFT);
    assert(!ui.interpolation && ui.target_fps==120);
    ui_press(&ui,X);
    for (int i=0;i<3;i++) ui_press(&ui,UP);
    ui_press(&ui,LEFT);
    ui_init(&restored,ini);
    assert(!restored.interpolation && restored.target_fps==60);
#endif
#endif
    ui_press(&ui,R1); ui_press(&ui,R1); ui_press(&ui,R1);
    ui_press(&ui,DOWN); ui_press(&ui,X);
    assert(ui.listen);
    ui_press(&ui,1u<<default_keys[1]);
    assert(!ui.listen && ui.tune.keys[0]==default_keys[1] && ui.tune.keys[1]==default_keys[0]);
    ui_init(&ui,ini);
    assert(ui.tune.keys[0]==default_keys[1] && ui.render_height==2160);
    // Invalid, duplicate map entries cannot leak bad keys into rendering.
    FILE *f=fopen(ini,"w");
    assert(f);
    fprintf(f,"bind_a = 3\nbind_b = 3\nrender_height = 42\ntrigger = 9999\n");
    assert(fclose(f)==0);
    ui_init(&ui,ini);
    assert(!memcmp(ui.tune.keys,default_keys,BIND_COUNT) && ui.render_height==480 && ui.tune.trigger==234);
    assert(ui.widescreen==default_wide); // Existing settings without the new key.
    ui.open=ui.show_debug=ui.show_fps=1;
    UiStats stats={.gx_fps=59.94f,.display_hz=60,.active_height=480};
    for (int i=0;i<5;i++) {
        UiPanels out=ui_draw(&ui,screen,1920,&stats);
        assert(out.count==3);
        for (int j=0;j<out.count;j++) {
            UiRect r=out.rects[j];
            assert(r.x>=0 && r.y>=0 && r.x+r.w<=1920 && r.y+r.h<=1080);
        }
        ui_press(&ui,R1);
    }
    check_reports(ini);
    check_notices(ini);
    check_updates();
    assert(remove(ini)==0 && remove(log)==0 && rmdir(data_path)==0);
    puts("Setup, splash, user handoff, input capture, texture install, remapping, reporting, notices, updates and HUD passed");
}
