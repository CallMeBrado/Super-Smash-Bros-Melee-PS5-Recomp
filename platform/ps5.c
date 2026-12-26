/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "app.h"
#include "game_config.h"
#include "guest.h"
#include "scanout.h"
#ifdef GCF_OPENGL
#include "gl_display.h"
#include "ui.h"
#endif

#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <ps5platform/kernel.h>
#include <ps5platform/videoout.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

extern int32_t sceUserServiceGetLoginUserIdList(int32_t users[4]);
extern int32_t sceUserServiceGetRegisteredUserIdList(int32_t users[16]);
extern int sceSystemServiceHideSplashScreen(void);
extern int sceKernelUsleep(uint32_t us);

#define DATA_DIR GCF_DATA_DIR
#define GAME_DIR GCF_GAME_DIR

static uint64_t time_us(void)
{
    struct timespec t = {0};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

#ifdef MELEE_BENCH
#include "melee_bench.h"
#endif

/* Close each entry so the first failed bring-up step survives a forced exit.
 * Keep these diagnostics local, with no account IDs. */
static void record(const char *stage, int rc)
{
    FILE *f = fopen(DATA_DIR "/platform.log", "a");
    if (f) {
        fprintf(f, "%llu %s %d (0x%08x)\n", (unsigned long long)time_us(), stage,
                rc, (unsigned)rc);
        fclose(f);
    }
}

static _Noreturn void stop(const char *stage, int rc)
{
    record(stage, rc);
    /* Returning from this CRT's main is unreliable on the homebrew launcher.
     * Leave the title closeable through the system UI. */
    for (;;) sceKernelUsleep(1000000);
}

typedef struct {
    int32_t user, handle;
    uint32_t previous, taps;
    uint64_t until[16];
} Slot;
#define EMPTY_SLOT { .user = -1, .handle = -1 }
static Slot slots[4] = {EMPTY_SLOT, EMPTY_SLOT, EMPTY_SLOT, EMPTY_SLOT};

/* The main thread owns user discovery, all opens/closes, and the UI.
 * A worker samples those same handles between frames. Serialize access
 * including the handoff to SI, never the render or the sleep. */
static struct {
    pthread_mutex_t lock;
    pthread_t thread;
    int attempted, active, stop, capture, touch_guard;
    uint32_t ui_buttons, ui_edges;
} poller = { .lock = PTHREAD_MUTEX_INITIALIZER };

static void close_pad(int i)
{
    scePadClose(slots[i].handle);
    slots[i] = (Slot)EMPTY_SLOT;
    if (!i) poller.ui_buttons = poller.ui_edges = poller.touch_guard = 0;
}

static int has_id(const int32_t users[4], int32_t id)
{
    for (int i = 0; i < 4; ++i)
        if (users[i] == id) return 1;
    return 0;
}

// A card belongs to the local profile that starts the title. A transient
// guest ID can be reused, so never give one a persistent card.
static int32_t save_owner = -1;
static int32_t launch_user(void)
{
    int32_t user = -1, logged_in[4], registered[16];
    memset(logged_in, -1, sizeof logged_in);
    memset(registered, -1, sizeof registered);
    if (sceUserServiceGetLoginUserIdList(logged_in) < 0) return -1;
    if (sceUserServiceGetForegroundUser(&user) < 0) {
        // The initial user can be someone else on a shared console.
        if (sceUserServiceGetInitialUser(&user) < 0) return -1;
        for (int i=0;i<4;++i)
            if (logged_in[i]!=-1 && logged_in[i]!=user) return -1;
    }
    if (user < 0 || user == 0xff || !has_id(logged_in,user) ||
        sceUserServiceGetRegisteredUserIdList(registered) < 0) return -1;
    for (int i=0;i<16;++i)
        if (registered[i]==user) return user;
    return -1;
}

/* Keep logged-in players in the same port even if the foreground user
 * changes or another controller is unplugged. Retry failed opens. */
static void refresh_users(void)
{
    int32_t users[4] = {-1,-1,-1,-1}, first = -1;
    int list_ok = sceUserServiceGetLoginUserIdList(users) == 0;
    if (sceUserServiceGetForegroundUser(&first)<0)
        sceUserServiceGetInitialUser(&first);
    for (int i = 0; i < 4; ++i) {
        if (list_ok && slots[i].handle >= 0 && !has_id(users, slots[i].user))
            close_pad(i);
    }
    for (int i = -1; i < 4; ++i) {
        int32_t id = i == -1 ? first : users[i];
        if (id == -1) continue;
        int free_slot = -1, assigned = 0;
        for (int j = 0; j < 4; ++j) {
            if (slots[j].user == id) assigned = 1;
            // Reserve P1 across sign-outs and controller reconnects.
            if (save_owner >= 0 && ((j == 0) != (id == save_owner))) continue;
            if (slots[j].handle < 0 && free_slot == -1) free_slot = j;
        }
        if (assigned || free_slot == -1) continue;
        int handle = scePadOpen(id, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);
        if (handle >= 0)
            slots[free_slot] = (Slot){.user = id, .handle = handle};
    }
}

#ifdef MELEE_ONLINE
int melee_online_user(int32_t owner,char name[64])
{
    if (launch_user()!=owner || owner<0 || owner==0xff) return 0;
    memset(name,0,64);
    return sceUserServiceGetUserName(owner,name,63)>=0;
}
#endif

static void sample_pads(AppPad pads[4], int owner)
{
    for (int i = 0; i < 4; ++i) {
        pads[i] = (AppPad){.lx = 128, .ly = 128, .rx = 128, .ry = 128};
        if (slots[i].handle < 0) continue;
        OrbisPadData d = {0};
        if (scePadReadState(slots[i].handle, &d) < 0) {
            if (owner) close_pad(i);
        } else if (d.connected) {
            pads[i] = (AppPad){d.buttons, d.leftStick.x, d.leftStick.y,
                d.rightStick.x, d.rightStick.y, d.analogButtons.l2, d.analogButtons.r2, 1};
        }
    }
}

static void read_pads(uint64_t now, AppPad pads[4])
{
    static uint64_t next_poll;
    pthread_mutex_lock(&poller.lock);
    if (now >= next_poll) {
        refresh_users();
        next_poll = now + 500000;
    }
    sample_pads(pads, 1);
    poller.ui_buttons = pads[0].buttons;
    /* The UI may see a touch before the next worker sample. Block guest
     * input immediately, including a second button held past release. */
    if (poller.ui_buttons & ORBIS_PAD_BUTTON_TOUCH_PAD) poller.touch_guard = 1;
    if (pads[0].connected) pads[0].buttons |= poller.ui_edges;
    poller.ui_edges = 0;
    pthread_mutex_unlock(&poller.lock);
}

#ifdef GCF_GUEST
/* Preserve brief press/release pairs for one NTSC input interval. Sticks
 * and triggers always use the latest sample. Never extend a direction
 * across an opposite press, or a button across a capture/disconnect. */
static void latch_taps(Slot *s, AppPad *pad, uint64_t now)
{
    uint32_t held = pad->buttons;
    uint32_t new_taps = (held & ~s->previous) & 0xffff;
    s->previous = held;
    s->taps |= new_taps;
    for (uint32_t bits = s->taps; bits; bits &= bits - 1) {
        unsigned i = __builtin_ctz(bits);
        uint32_t bit = 1u << i;
        if (new_taps & bit) s->until[i] = now + 16684;
        if (now >= s->until[i] || ((bit & 0xf0) && (held & (1u << (i ^ 2)))))
            s->taps &= ~bit;
    }
    pad->buttons |= s->taps;
}

static void publish_pads(AppPad pads[4], uint64_t now)
{
    uint32_t buttons = pads[0].buttons;
    if (!pads[0].connected) poller.ui_edges = 0;
    else if (poller.capture) poller.ui_edges |= buttons & ~poller.ui_buttons;
    poller.ui_buttons = buttons;
    if (poller.capture || (buttons & ORBIS_PAD_BUTTON_TOUCH_PAD)) poller.touch_guard = 1;
    if (!buttons) poller.touch_guard = 0;
    for (int i = 0; i < 4; ++i) {
        if (!pads[i].connected || (!i && (poller.capture || poller.touch_guard))) {
            slots[i].taps = slots[i].previous = 0;
            pads[i] = (AppPad){0, 128, 128, 128, 128, 0, 0, pads[i].connected};
        } else {
            latch_taps(&slots[i], &pads[i], now);
        }
    }
    guest_set_pads(pads);
}

static void *poll_pads(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&poller.lock);
        if (poller.stop) {
            pthread_mutex_unlock(&poller.lock);
            return NULL;
        }
        AppPad pads[4];
        sample_pads(pads, 0);
        publish_pads(pads, time_us());
        pthread_mutex_unlock(&poller.lock);
        sceKernelUsleep(4000);
    }
}

int ps5_capture_pad(int captured)
{
#ifdef MELEE_BENCH
    if (bench.active && bench.scripted) return 0;
#endif
    /* The first call is after guest_boot(). If thread creation fails the
     * original frame-sampled path remains the sole writer for this run. */
    pthread_mutex_lock(&poller.lock);
    poller.capture = captured;
    if (!captured) poller.ui_edges = 0;
    pthread_mutex_unlock(&poller.lock);
    if (!poller.attempted) {
        poller.attempted = 1;
        int rc = pthread_create(&poller.thread, NULL, poll_pads, NULL);
        poller.active = rc == 0;
        record("pad poller", rc);
    }
    return poller.active;
}
#endif

static void stop_pad_poller(void)
{
    if (!poller.active) return;
    pthread_mutex_lock(&poller.lock);
    poller.stop = 1;
    pthread_mutex_unlock(&poller.lock);
    pthread_join(poller.thread, NULL);
    poller.active = 0;
}

static struct ps5_video_out_buffer frames[2];

static void register_scanout(int video)
{
    enum { align = 2 << 20, size = FRAME_SLOT * 2, wc_garlic = 3 };
    int64_t physical = 0;
    int rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                                           size, align, wc_garlic, &physical);
    if (rc < 0) stop("scanout allocation", rc);
    void *base = NULL;
    rc = sceKernelMapDirectMemory(&base, size, PS5_KERNEL_PROT_CPU_READ | PS5_KERNEL_PROT_CPU_WRITE |
                                 PS5_KERNEL_PROT_GPU_READ | PS5_KERNEL_PROT_GPU_WRITE, 0, physical, align);
    if (rc < 0) stop("scanout mapping", rc);
    memset(base, 0, size);
    for (size_t off = 0; off < size; off += 64)
        _mm_clflush((uint8_t *)base + off);
    _mm_mfence();
    frames[0].data = base;
    frames[1].data = (uint8_t *)base + FRAME_SLOT;
    uint64_t attrs[PS5_VIDEO_OUT_ATTRIBUTE_BYTES / 8] = {0};
    sceVideoOutSetBufferAttribute2(attrs, PS5_VIDEO_OUT_PIXEL_FORMAT_B8G8R8A8_SDR,
                                  PS5_VIDEO_OUT_TILING_64KB_R_X, FRAME_W, FRAME_H, 0, 0, 0);
    rc = sceVideoOutRegisterBuffers2(video, 0, 0, frames, 2, attrs, 0, NULL);
    if (rc < 0) stop("buffer registration", rc);
}

static int finish_flip(int video)
{
    int rc;
    while ((rc=sceVideoOutIsFlipPending(video))>0) {
        rc=sceVideoOutWaitVblank(video);
        if (rc<0) break;
    }
    return rc;
}

int main(void)
{
    mkdir(DATA_DIR, 0755);
    record("start", 0);
    record("user service", sceUserServiceInitialize(NULL));
    record("pad service", scePadInit());
    for (int try_user=0;try_user<10 && save_owner<0;++try_user) {
        save_owner=launch_user();
        if (save_owner<0) sceKernelUsleep(50000);
    }
    uint32_t *pixels = calloc(FRAME_W * FRAME_H, sizeof(*pixels));
    if (!pixels) stop("staging allocation", -1);
    unsigned hz=0;
    int video=-1,rc=0;
#ifdef GCF_OPENGL
    Ui saved;
    ui_init(&saved,DATA_DIR "/port-settings.ini");
    hz=gl_display_init(saved.render_height,saved.target_fps,record);
    if (!hz && saved.target_fps==120) {
        record("120 Hz unavailable, retrying at 60 Hz",0);
        hz=gl_display_init(saved.render_height,60,record);
    }
#endif
    if (!hz) {
        /* The launcher and errors must remain usable if GL fails. */
        video=sceVideoOutOpen(PS5_VIDEO_OUT_USER_SYSTEM,0,0,NULL);
        if (video<0) stop("video open",video);
        hz=60;
        rc=sceVideoOutSetFlipRate(video,0);
        if (rc<0) stop("flip rate",rc);
        register_scanout(video);
    }
    record("display Hz",(int)hz);
    app_init(GAME_DIR, DATA_DIR, hz);
    app_save_user(save_owner);
#ifdef MELEE_BENCH
    benchmark_start(!saved.anonymous_logs);
#endif

    int splash_visible=1;
    for (int64_t frame=1;;++frame) {
        uint64_t now=time_us();
        AppPad pads[4];
        read_pads(now,pads);
#ifdef MELEE_BENCH
        benchmark_pad(&pads[0],now);
#endif
        app_frame(pixels,FRAME_W,now,pads);
#ifdef GCF_OPENGL
        if (gl_display_active()) {
#ifdef MELEE_BENCH
            benchmark_menu_save(pixels);
            benchmark_readback();
            uint64_t rendered=time_us();
#endif
            rc=gl_display_swap(pixels);
#ifdef MELEE_BENCH
            benchmark_frame(now,rendered,time_us());
#endif
            if (rc<0) break;
            int cap=app_target_fps();
            if (cap>0 && cap<(int)hz) {
                uint64_t elapsed=time_us()-now;
                uint64_t target=1000000u/(unsigned)cap;
                if (elapsed+500<target) sceKernelUsleep((uint32_t)(target-elapsed-500));
            }
        } else
#endif
        {
            int index=(int)((frame-1)&1);
            scanout_copy(frames[index].data,pixels);
            rc=sceVideoOutSubmitFlip(video,index,PS5_VIDEO_OUT_FLIP_VSYNC,frame);
            if (rc<0 || (rc=finish_flip(video))<0) break;
        }
        if (splash_visible && app_launch_ready()) {
            record("first content frame, hide splash",sceSystemServiceHideSplashScreen());
            splash_visible=0;
        }
    }

    record("video error",rc);
    stop_pad_poller();
    app_shutdown();
    for (int i=0;i<4;++i)
        if (slots[i].handle>=0) scePadClose(slots[i].handle);
#ifdef GCF_OPENGL
    if (gl_display_active()) gl_display_shutdown();
#endif
    free(pixels);
    stop("stopped",rc);
}
