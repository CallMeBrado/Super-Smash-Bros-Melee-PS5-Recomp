/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "app.h"
#include "game_config.h"
#include "guest.h"
#ifdef MELEE_ONLINE
#include "arena/arena.h"
#include "arena/art.h"
#include "arena/stages.h"
#endif
#include "reports.h"
#include "setup.h"
#include "ui.h"
#ifdef GCF_OPENGL
#include "gl_display.h"
#endif
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum Stage { LOADING, SETUP, RUNNING, FAILED };
static struct {
    Ui ui;
    UiStats stats;
    enum Stage stage;
    const char *problem;
    char data[512], image[512], ini[512], log[512];
    int32_t user;
    bool booted, block_input, pack_setup;
    uint32_t previous;
    uint64_t mark, notice_end;
    unsigned samples, last_vi, last_gx, last_mid, peak;
#ifdef GCF_OPENGL
    unsigned ticket;
    unsigned char *rgb;
    int shot_width, shot_height;
#endif
} app;

static void record(const char *message)
{
    if (!app.log[0]) return;
    FILE *out=fopen(app.log,"a");
    if (out) {
        fprintf(out,"%s %s\n",GCF_DISC_ID,message);
        fclose(out);
    }
}

static void fail(const char *problem)
{
    app.stage=FAILED;
    app.problem=problem;
    record(problem);
    reports_problem(problem);
}

static bool path(char *out, size_t size, const char *base, const char *name)
{
    int n=snprintf(out,size,"%s/%s",base,name);
    if (n>=0 && (size_t)n<size) return true;
    out[0]=0;
    fail("Game path too long.");
    return false;
}

void app_init(const char *game_dir, const char *data_dir, unsigned hz)
{
    memset(&app,0,sizeof app);
#ifdef __PROSPERO__
    app.user=-1;
#else
    app.user=1;
#endif
    ui_init(&app.ui,NULL);
    if (!game_dir || !data_dir || strlen(data_dir)>=sizeof app.data) {
        fail("Invalid game or data directory.");
        return;
    }
    strcpy(app.data,data_dir);
    setup_discard_partial(app.data);
    reports_init(app.data);
    if (!path(app.log,sizeof app.log,data_dir,"boot.log") ||
        !path(app.ini,sizeof app.ini,data_dir,"port-settings.ini") ||
        !path(app.image,sizeof app.image,game_dir,"game.iso")) return;
    ui_init(&app.ui,app.ini);
    app.stats.active_height=app.ui.render_height;
    app.stats.display_hz=hz;
    app.block_input=true;
    if (setup_valid_disc(app.image)) return;
    if (!path(app.image,sizeof app.image,data_dir,"game.iso")) return;
    if (!setup_valid_disc(app.image)) {
        app.stage=SETUP;
        record(setup_start(data_dir) ? "Waiting for browser upload" : "Setup unavailable");
    }
}

void app_save_user(int32_t user) { if (!app.booted) app.user=user; }
int app_target_fps(void) { return app.ui.target_fps; }
int app_interpolation(void) { return app.ui.interpolation && app.ui.target_fps==120 && app.stats.display_hz>=120; }
int app_launch_ready(void) { return app.stage!=LOADING; }

#ifdef GCF_GUEST
static void apply_options(void)
{
    Ui *u=&app.ui;
    guest_tuning(&u->tune);
    int limit=guest_options(u->volume,u->dead_zone,u->sensitivity,u->widescreen,u->anisotropy);
    u->max_anisotropy=limit>0 ? limit : 1;
#ifdef GCF_OPENGL
    gl_display_picture(u->picture);
#endif
}

static void boot(void)
{
    if (app.user<0 || app.user==0xff) {
        fail("Relaunch from a registered local user to load a save.");
        return;
    }
#ifdef GCF_OPENGL
    if (!gl_display_active()) {
        fail("OpenGL startup failed. See platform.log in the data directory.");
        return;
    }
#endif
    record("Starting game");
    apply_options();
    app.ui.pack_installed=guest_texture_pack(app.data,app.ui.hd_textures)!=0;
    app.ui.pack_active=app.ui.pack_installed && app.ui.hd_textures;
#ifdef MELEE_ONLINE
    if (arena_stages_init(app.data)) record("Stage previews ready");
#endif
    int result=guest_boot(app.image,app.data,app.stats.active_height,app.ui.widescreen,app.user);
    if (result<0) {
        fail(result==GUEST_SAVE_FAILED ? "Unable to open the memory card. Check storage and backups."
                                       : "Game startup failed. Check the disc revision and renderer log.");
        return;
    }
    app.booted=true;
#ifdef MELEE_ONLINE
    arena_init(app.data,app.user);
    arena_art_init(app.image);
#endif
    app.stats.audio_active=result>0;
    apply_options();
    record(result ? "Started with audio" : "Started without audio");
}

static void sample_stats(const AppPad pads[4], uint64_t now)
{
    unsigned gx=guest_presented(), vi=guest_retraces(), mid=guest_midpoints();
    if (gx && app.stage==LOADING) {
        record("First GX frame");
        app.stage=RUNNING;
    }
    app.stats.pad_mask=0;
    for (int i=0;i<4;i++) if (pads[i].connected) app.stats.pad_mask|=1u<<i;
    unsigned peak=guest_peak();
    if (peak>app.peak) app.peak=peak;
    if (!app.mark || now<app.mark) {
        app.mark=now;
        app.last_gx=gx;
        app.last_mid=mid;
        app.last_vi=vi;
        app.samples=0;
    } else ++app.samples;
    if (now-app.mark>=500000) {
        float scale=1000000.f/(float)(now-app.mark);
        app.stats.fps=app.samples*scale;
        app.stats.sim_hz=(vi-app.last_vi)*scale;
        app.stats.gx_fps=(gx-app.last_gx)*scale;
        app.stats.generated_fps=(mid-app.last_mid)*scale;
        app.stats.audio_peak=app.peak;
        app.peak=app.samples=0;
        app.mark=now;
        app.last_gx=gx;
        app.last_mid=mid;
        app.last_vi=vi;
    }
}
#endif

/* Never read the scanout or the UI. Request a downsampled copy from
 * the current guest texture, then check the fence on later frames. */
static void report_frame(uint64_t now)
{
    int state=app.stage==FAILED ? -1 : app.stage==RUNNING ? 2 : 1;
    bool allow=
#ifdef MELEE_ONLINE
               !arena_active() &&
#endif
               app.ui.anonymous_logs && !app.ui.open &&
               !app.pack_setup && state==2 && app.booted;
#ifndef GCF_OPENGL
    allow=false;
#endif
#ifdef GCF_GUEST
    if (state==2) {
        char stage[48]="";
        const unsigned target=guest_context(stage,sizeof stage);
        reports_game(guest_presented(),target,stage);
    }
#endif
    reports_tick(app.ui.anonymous_logs,allow,now,(unsigned)(app.stats.gx_fps+.5f),
                 (unsigned)app.stats.active_height,app.stats.pad_mask,GCF_ENTRY,state);
    app.ui.report_status=reports_status();
    app.ui.update=reports_update();
    if (app.ui.check_update) {
        app.ui.check_update=0;
        reports_check_update();
    }
#ifdef GCF_OPENGL
    if (app.ticket) {
        if (!allow || !reports_pending(app.ticket)) {
            gl_display_cancel_game();
        } else {
            int ready=gl_display_take_game(app.rgb,app.shot_width,app.shot_height);
            if (!ready) return;
            if (ready<0) gl_display_cancel_game();
            reports_finish_frame(app.ticket,ready>0);
        }
        app.ticket=0;
        app.rgb=NULL;
    }
    if (allow) {
        app.ticket=reports_want_frame(&app.rgb,&app.shot_width,&app.shot_height);
        if (app.ticket && !gl_display_request_game(app.shot_width,app.shot_height)) {
            reports_finish_frame(app.ticket,false);
            app.ticket=0;
            app.rgb=NULL;
        }
    }
#endif
}

/* Notices sent from the dashboard, across the top for eight seconds. One that
 * arrives while notifications are off waits until they are switched on, and
 * one that arrives during Online Play waits until it ends. */
static void show_notice(uint64_t now)
{
    Ui *u=&app.ui;
    bool allow=u->notifications;
#ifdef MELEE_ONLINE
    allow=allow && !arena_active();
#endif
    if (!allow || now>=app.notice_end) u->notice[0]=0;
    if (allow && !u->notice[0] && reports_notice(u->notice,sizeof u->notice)) {
        app.notice_end=now+8000000;
        record("Notice shown");
    }
}

void app_frame(uint32_t *dst, int stride, uint64_t now, const AppPad pads[4])
{
    uint32_t buttons=pads[0].connected ? pads[0].buttons : 0;
    uint32_t press=buttons & ~app.previous;
    app.previous=buttons;
    if (app.stage==SETUP || app.pack_setup) {
        SetupStatus status;
        setup_poll(&status);
        if (app.pack_setup && (press & (0x2000 | 0x100000))) {
            setup_stop();
            setup_poll(&status);
            if (status.complete) ui_pack_installed(&app.ui);
            app.pack_setup=false;
            app.mark=0;
            app.ui.wait_release=1;
        } else if (!app.pack_setup && status.complete) {
            setup_stop();
            app.stage=LOADING;
        } else {
            if (status.failed && (press & 0x4000)) {
                if (app.pack_setup) setup_start_pack(app.data);
                else setup_start(app.data);
                setup_poll(&status);
            }
            setup_draw(dst,stride,&status);
            return;
        }
    }
#ifdef GCF_GUEST
    if (app.stage==LOADING && !app.booted) boot();
    if (app.booted) {
        int consume=0;
        if (app.stage==RUNNING && !app.block_input) {
#ifdef MELEE_ONLINE
            if (!app.ui.open) consume=arena_input(pads[0],now);
            if (!arena_active() && !consume)
#endif
            consume=ui_input(&app.ui,buttons,now);
        }
        if (app.ui.open) apply_options();
        if (app.ui.upload_pack) {
            app.ui.upload_pack=0;
            app.pack_setup=true;
            setup_start_pack(app.data);
        }
        app.ui.stick_x=pads[0].connected ? (int)pads[0].lx-128 : 0;
        app.ui.stick_y=pads[0].connected ? (int)pads[0].ly-128 : 0;
        AppPad input[4];
        memcpy(input,pads,sizeof input);
        if (!buttons) app.block_input=false;
        if (consume || app.block_input)
            input[0]=(AppPad){0,128,128,128,128,0,0,pads[0].connected};
        const AppPad *frame=input;
#ifdef __PROSPERO__
        if (ps5_capture_pad(consume || app.block_input)) frame=NULL;
#endif
        app.stats.wide_frame=guest_update(frame,dst,stride,app.ui.anti_aliasing,app.ui.sharpness)!=FRAME_STANDARD;
        sample_stats(pads,now);
        if (app.stage==RUNNING) {
            report_frame(now);
            show_notice(now);
            UiPanels panels=ui_draw(&app.ui,dst,stride,&app.stats);
#ifdef GCF_OPENGL
            for (int i=0;i<panels.count;i++) {
                UiRect r=panels.rects[i];
                if (!i && panels.cutout) gl_display_badge(dst,r.x,r.y,r.w,r.h);
                else gl_display_overlay(dst,r.x,r.y,r.w,r.h);
            }
#else
            (void)panels;
#endif
            return;
        }
    }
#else
    if (app.stage==LOADING) fail("Build this title with a recompiled guest.");
#endif
    report_frame(now);
    for (int y=0;y<1080;y++) memset(dst+stride*y,0,1920*sizeof *dst);
    if (app.stage==FAILED)
        ui_label(dst,stride,170,550,32,0xffffffff,app.problem);
}

void app_shutdown(void)
{
#ifdef GCF_OPENGL
    if (app.ticket) gl_display_cancel_game();
#endif
#ifdef MELEE_ONLINE
    if (app.booted) arena_shutdown();
#endif
    reports_shutdown();
    if (app.stage==SETUP || app.pack_setup) setup_stop();
#ifdef GCF_GUEST
    if (app.booted) guest_shutdown();
#endif
    record("Closing");
}
