// SPDX-License-Identifier: GPL-3.0-or-later
// One guest per process, with GL exclusively owned by the display thread.
#include "guest.h"
#ifdef MELEE_ONLINE
#include "arena/arena.h"
#endif
#include "gl_display.h"
#include "gl_hd.h"
#ifdef MELEE_WIDESCREEN
#include "widescreen.h"
#endif
#include "gl_render.h"
#include "hd.h"
#include "pads.h"
#include "runtime.h"
#include "save_card.h"
#include "sound.h"
#include "gx/gl.h"
#include <atomic>
#include <cstdio>

#ifdef MELEE_INTERPOLATION
#include "pairs.h"
namespace interp {
bool replay=false;
size_t replay_start=0;
const uint8_t *positions=nullptr;
static Feed pairs;
}
unsigned guest_midpoints() { return interp::pairs.added; }
extern "C" unsigned melee_eligible() { return interp::pairs.eligible; }
#else
unsigned guest_midpoints() { return 0; }
#endif

uint32_t boot_load(const char *);
extern std::atomic<uint32_t> g_vi_retrace_count;

namespace {
std::atomic<unsigned> controls{(100u<<8)|15u};
std::atomic<uint64_t> bindings{0};
unsigned presented;
int filter=1;
bool gpu,started,wide,front_wide;
int render_height;
}

int guest_boot(const char *image,const char *data,int height,int widescreen,int32_t user) {
    if (started || !gl_display_active()) return -1;
    render_height=height;
    g_save_dir=data;
    g_memcard_path=save_card::select_profile(data,user);
    if (!g_memcard_path) return GUEST_SAVE_FAILED;
    for (auto &enabled:g_log_enabled) enabled=false;
    mem_init();
    wide=widescreen!=0;
    char cache[600];
    if (std::snprintf(cache,sizeof cache,"%s/gl-shaders.bin",data)>=int(sizeof cache)) return -1;
    // Leave room for live aspect changes without rebuilding the GX
    // backend. Non-game screens are presented in their native frame.
#ifdef MELEE_WIDESCREEN
    gpu=gl_render::configure(height,true,cache);
#else
    gpu=gl_render::configure(height,wide,cache);
#endif
    if (!gpu) return -1;
    gl_render::set_anisotropy(filter);
    timing_init();
    clock_set_scale(1.0);
#ifdef MELEE_REALTIME
    // Heavy fights can exhaust the generic two-ticks-per-loop estimate
    // before retrace. Charge one tick per back edge, keeping the VI rate,
    // elapsed-time scale, frame step and every physics update unchanged.
    clock_set_cpu_scale(2.0);
#endif
    uint32_t entry=boot_load(image);
    if (entry!=GCF_ENTRY || !recomp_is_function(entry)) return -1;
    if (!save_card::ready()) return GUEST_SAVE_FAILED;
    GLint major=0,minor=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    hd::start(glCompressedTexImage2D && (major>4 || (major==4 && minor>=2)),true);
    gl_hd::start();
    bool audio=audio_open();
    started=true;
    threads_start_boot(entry);
    return audio ? 1 : 0;
}

unsigned guest_retraces() { return g_vi_retrace_count.load(); }
unsigned guest_presented() { return presented; }
extern "C" __attribute__((weak)) unsigned guest_context(char *stage, size_t size) {
    if (size) *stage=0;
    return 0;
}
unsigned guest_peak() { return audio_peak(); }

int guest_options(int volume,int dead_zone,int sensitivity,int widescreen,int anisotropy) {
    wide=widescreen!=0;
    audio_set_volume(volume);
    controls.store((unsigned(sensitivity)<<8)|unsigned(dead_zone));
    filter=anisotropy;
    if (!gpu) return 1;
    gl_render::set_anisotropy(filter);
    return gl_render::anisotropy_limit();
}
void guest_tuning(const Tuning *settings) { bindings.store(control_word(settings)); }
void guest_set_pads(const AppPad pads[4]) {
    const unsigned options=controls.load();
    const uint64_t keys=bindings.load();
    for (int i=0;i<4;++i) {
        auto p=game_pad(pads[i],options&255,options>>8,keys);
#ifdef MELEE_ONLINE
        if (!i) {
            uint64_t mask=p.buttons&0xfff;
            for (uint8_t b:{uint8_t(p.stick_x-128),uint8_t(p.stick_y-128),uint8_t(p.cstick_x-128),
                           uint8_t(p.cstick_y-128),p.trig_l,p.trig_r}) mask=mask*256+b;
            arena_pad(mask);
        }
#endif
        pad_set_state(i,p);
    }
}
FrameLayout guest_update(const AppPad pads[4],uint32_t *,int,int aa,int sharpness) {
    if (pads) guest_set_pads(pads);
    // Execute in order. A non-presenting batch can carry EFB writebacks,
    // texture retirement or the first section of a split display copy.
    // A zero-time poll can replace a nearly ready GX frame with the last
    // image for a whole 60 Hz scanout. Give the producer part of one refresh.
    // Keep this off during boot, higher output rates and host diagnostics.
    int wait_ms=0;
#ifdef __PROSPERO__
    if (presented && app_target_fps()==60) wait_ms=7;
#endif
#ifdef MELEE_INTERPOLATION
    auto &pair=interp::pairs;
    const bool smooth=app_interpolation()!=0;
    pair.configure(render_height,wide,smooth);
    if (pair.endpoint) {
        interp::replay_start=pair.prefix;
        interp::replay=true;
        const bool complete=gl_render::submit(*pair.endpoint);
        interp::replay=false;
        interp::replay_start=0;
        if (complete) ++presented;
        pair.endpoint.reset();
        if (presented) gl_display_game_region(gl_render::texture(),front_wide,aa,sharpness,gl_render::visible_fraction());
        return front_wide ? FRAME_WIDE : FRAME_STANDARD;
    }
    // Hold a nearly-ready pair for at most part of this 8.33 ms refresh
    // before repeating the previous image. Commands are never discarded.
    if (smooth && presented) wait_ms=4;
#endif
    for (int i=0;i<8;++i) {
#ifdef MELEE_INTERPOLATION
        pair.take(wait_ms,wide);
        auto &batch=pair.current.batch;
#else
        auto batch=gx::take_batch(wait_ms);
#endif
        wait_ms=0;
        if (i==0 || batch) gl_hd::pump(batch.get(),presented!=0);
        if (!batch) break;
#ifdef MELEE_INTERPOLATION
        const bool expanded=pair.current.expanded;
        if (smooth && pair.on_time()) {
            interp::positions=pair.current.mid.packed.data();
            const bool drawn=gl_render::submit(*batch);
            interp::positions=nullptr;
            if (drawn) {
                ++pair.added;
                pair.prefix=pair.current.prefix;
                pair.endpoint=std::move(batch);
                front_wide=expanded;
                break;
            }
        }
#elif defined(MELEE_WIDESCREEN)
        const bool expanded=wide && melee::widen(*batch);
#else
        const bool expanded=wide;
#endif
        if (gl_render::submit(*batch)) {
            front_wide=expanded;
            ++presented;
            break;
        }
    }
    if (presented) gl_display_game_region(gl_render::texture(),front_wide,aa,sharpness,gl_render::visible_fraction());
    return front_wide ? FRAME_WIDE : FRAME_STANDARD;
}
void guest_shutdown() {
#ifdef MELEE_INTERPOLATION
    interp::pairs.stop();
#endif
    if (started) {
        threads_request_quit();
        audio_close();
    }
    if (gpu) {
        gl_hd::stop();
        gl_render::shutdown();
        gpu=false;
    }
    hd::stop();
}
