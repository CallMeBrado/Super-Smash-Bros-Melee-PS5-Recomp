// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated Linux renderer for locally supplied GALE01 revision 2 discs.
// Links the VS lifecycle with no network transport, user profile or PS5 hooks.
#include "arena/arena.h"
#include "arena/stages.h"
#include "gl_display.h"
#include "gl_hd.h"
#include "gl_render.h"
#include "guest.h"
#include "runtime.h"
#include "setup.h"
#include "widescreen.h"
#include <glad/gl.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
int stage;
uint32_t hide_hud;
std::atomic<unsigned> frames;
std::atomic<bool> in_match;
constexpr int screen_w=1920,screen_h=1080;

void log_message(const char *message,int value) {
    std::fprintf(stderr,"%s %d\n",message,value);
}

// The battle camera is deliberately framed high to track jumps. Position
// the static platform nearer the middle for a landscape voting card.
void compose(gx::Batch &batch) {
    if (!melee::widen(batch)) return;
    float offset=0.f, zoom=1.f;
    switch (stage) {
    case 31: offset=-.27f; zoom=1.06f; break;
    case 32: offset=-.35f; break;
    case 3: offset=-.15f; break;
    case 8: offset=-.08f; zoom=1.19f; break;
    case 28: zoom=1.09f; break;
    case 10: offset=-.19f; break;
    default: break;
    }
    for (auto &s:batch.states) if (melee::stage_camera(s)) {
        s.proj[0]*=zoom;
        s.proj[2]*=zoom;
        s.proj[3]+=offset;
    }
}

bool save(const char *path) {
    std::vector<uint8_t> rgba(screen_w*screen_h*4);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    glReadPixels(0,0,screen_w,screen_h,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    if (glGetError()) return false;
    int w=stage_preview_width(stage),h=w*9/16,scale=screen_w/w;
    std::vector<uint32_t> out(w*h);
    bool visible=false;
    for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
        int red=0,green=0,blue=0;
        for (int j=0;j<scale;j++) for (int i=0;i<scale;i++) {
            const auto *p=&rgba[4*((screen_h-1-y*scale-j)*screen_w+x*scale+i)];
            red+=p[0];green+=p[1];blue+=p[2];
        }
        int n=scale*scale;
        uint32_t rgb=((red/n)<<16)|((green/n)<<8)|(blue/n);
        visible|=rgb!=0;
        out[y*w+x]=0xff000000|rgb;
    }
    if (!visible) return false;
    FILE *f=std::fopen(path,"wb");
    if (!f) return false;
    bool ok=std::fwrite(out.data(),sizeof(uint32_t),out.size(),f)==out.size();
    return !std::fclose(f) && ok;
}
}

// The offline tool substitutes a deterministic plan for matchmaking.
bool arena_wait_at_menu(bool allowed,bool,ArenaPlan *out) {
    if (!allowed || frames<45) return false;
    *out={2,0,15390,unsigned(stage),{2,8,0,0}};
    return true;
}
void arena_returned() { std::_Exit(4); }
void arena_failure(const char *why) { std::fprintf(stderr,"%s\n",why);std::_Exit(5); }
bool arena_ready() { return true; }
bool arena_presentation(int) { return false; }
bool arena_exchange(unsigned,uint32_t,uint64_t pads[4]) {
    mem_w32(0x80452C6C,4); // GALE01 fixed camera
    if (hide_hud) mem_w8(hide_hud,1); // GALE01 ifAll_HideHUD
    in_match=true;
    std::memset(pads,0,4*sizeof *pads);
    return true;
}
void arena_tie(unsigned,unsigned,const unsigned*,const unsigned*) { std::_Exit(6); }
void arena_end(unsigned,unsigned,const unsigned*,const unsigned*) { std::_Exit(6); }

// Suppress fighter, shadow, reflection and HUD draw callbacks only in
// the host tool. Preserve ordinary stage setup, animation and lighting.
extern "C" void __wrap_fn_80080E18(CPU*) {}
extern "C" void __wrap_fn_800872BC(CPU *c) { c->r[3]=0; }
extern "C" void __real_fn_8039069C(CPU*);
extern "C" void __wrap_fn_8039069C(CPU *c) {
    if (mem_r8(0x80479d30)==2) hide_hud=c->r[13]-18760;
    unsigned link=c->r[5];
    if (mem_r8(0x80479d30)==2 && (c->r[4]==0x80080e18 || link==10 || link==11 || link==5))
        c->r[4]=0x80144F50; // no-op
    __real_fn_8039069C(c);
}

int main(int argc,char **argv) {
    if (argc!=5 || !setup_valid_disc(argv[1])) return 2;
    stage=std::atoi(argv[3]);
    if (!stage_preview_width(stage)) return 2;
    alarm(90);
    setenv("EGL_PLATFORM","surfaceless",1);
    setenv("MESA_SHADER_CACHE_DISABLE","true",1);
    if (!gl_display_init(1080,60,log_message)) return 1;
    AppPad pads[4]={{0,128,128,128,128,0,0,1}};
    guest_set_pads(pads);
    if (guest_boot(argv[1],argv[2],720,1,1)<0) return 3;
    unsigned step=0;
    for (;;) {
        auto batch=gx::take_batch(5);
        if (!batch) continue;
        gl_hd::pump(batch.get(),frames>0);
        if (in_match) compose(*batch);
        if (!gl_render::submit(*batch)) continue;
        ++frames;
        if (!in_match) continue;
        if (++step!=115) continue;
        gl_display_game_region(gl_render::texture(),1,0,0,gl_render::visible_fraction());
        bool ok=save(argv[4]);
        std::fflush(nullptr);
        std::_Exit(ok?0:7);
    }
}
