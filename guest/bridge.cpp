// SPDX-License-Identifier: GPL-3.0-or-later
// One guest per process, with GL exclusively owned by the display thread.
#include "guest.h"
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

#ifdef MELEE_TEST_120
#include "pairs.h"
namespace interp {
bool replay=false;
static Pairs pairs;
}
extern "C" unsigned melee_midpoints() { return interp::pairs.added; }
extern "C" unsigned melee_eligible() { return interp::pairs.eligible; }
#endif

uint32_t boot_load(const char *);
extern std::atomic<uint32_t> g_vi_retrace_count;

namespace {
std::atomic<unsigned> controls{(100u<<8)|15u};
std::atomic<uint64_t> bindings{0};
unsigned presented;
int filter=1;
bool gpu,started,wide,front_wide;
}

int guest_boot(const char *image,const char *data,int height,int widescreen,int32_t user) {
    if (started || !gl_display_active()) return -1;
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
    for (int i=0;i<4;++i)
        pad_set_state(i,game_pad(pads[i],options&255,options>>8,keys));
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
#ifdef MELEE_TEST_120
    auto &pair=interp::pairs;
    const bool smooth=melee_test_enabled() && gl_display_refresh()>=120 && app_target_fps()==120;
    if (pair.endpoint) {
        interp::replay=true;
        const bool complete=gl_render::submit(*pair.endpoint);
        interp::replay=false;
        if (complete) ++presented;
        pair.previous=std::move(pair.endpoint);
        if (presented) gl_display_game(gl_render::texture(),front_wide,aa,sharpness);
        return front_wide ? FRAME_WIDE : FRAME_STANDARD;
    }
    if (smooth && presented) wait_ms=2;
#endif
    for (int i=0;i<8;++i) {
        auto batch=gx::take_batch(wait_ms);
        wait_ms=0;
        if (i==0 || batch) gl_hd::pump(batch.get(),presented!=0);
        if (!batch) break;
#ifdef MELEE_WIDESCREEN
        const bool expanded=wide && melee::widen(*batch);
#else
        const bool expanded=wide;
#endif
#ifdef MELEE_TEST_120
        const bool eligible=smooth && interp::safe(*batch);
        if (eligible && pair.plan(*batch,expanded)) {
            pair.mid.packed.swap(batch->packed);
            const bool drawn=gl_render::submit(*batch);
            pair.mid.packed.swap(batch->packed);
            if (drawn) {
                ++pair.added;
                pair.endpoint=std::move(batch);
                front_wide=expanded;
                break;
            }
        }
        pair.previous.reset();
#endif
        if (gl_render::submit(*batch)) {
#ifdef MELEE_TEST_120
            if (eligible) pair.previous=std::move(batch);
#endif
            front_wide=expanded;
            ++presented;
            break;
        }
    }
    if (presented) gl_display_game(gl_render::texture(),front_wide,aa,sharpness);
    return front_wide ? FRAME_WIDE : FRAME_STANDARD;
}
void guest_shutdown() {
#ifdef MELEE_TEST_120
    interp::pairs.previous.reset();
    interp::pairs.endpoint.reset();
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
