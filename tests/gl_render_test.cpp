// SPDX-License-Identifier: GPL-3.0-or-later
// No disc required. Feed GX display copies and a synthetic triangle through
// the real GL backend and check the output and PS5 compositor on Mesa.
#include "gl_display.h"
#include "../games/melee/src/widescreen.h"
#include "gl_render.h"
#include "gl_hd.h"
#include "gx/render_gl.h"
#include <glad/gl.h>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace interp { bool replay=false; size_t replay_start=0; const uint8_t *positions=nullptr; }
namespace gx {
Batch::~Batch()=default;
std::atomic<bool> g_renderer_writes_back;
void copy_writeback_done(uint32_t,std::vector<uint8_t>&&) { assert(false); }
}
uint32_t vi_display_height() { return 480; }
static void note(const char *key,int n) { std::printf("%s %d\n",key,n); }

static gx::Batch display(unsigned lines, unsigned dest, int channel) {
    gx::Batch batch;
    gx::PixelState state{};
    state.num_colors=1;
    state.proj[0]=state.proj[2]=1;
    state.proj[5]=-.5f;
    state.viewport[0]=state.viewport[3]=320;
    state.viewport[1]=state.viewport[4]=240;
    state.viewport[2]=state.viewport[5]=16777215.f;
    state.bp[0x21]=(639<<12)|479;
    state.bp[0x40]=0x1f;
    state.bp[0x41]=0x18;
    state.bp[0xc0]=0x08fffa;
    state.bp[0xc1]=0x08ffd0;
    state.bp[0xf3]=0x3f0000;
    state.bp[0xf6]=4;
    state.bp[0xf7]=14;
    batch.states.push_back(state);
    batch.indices={0,1,2,2,1,3};
    batch.verts.resize(4);
    batch.packed.resize(4*gx::packed_stride(0));
    for (int i=0;i<4;i++) {
        auto &v=batch.verts[i];
        v.pos[0]=(i&1) ? 1.5f : -1.5f;
        v.pos[1]=(i&2) ? 1.5f : -1.5f;
        v.pos[2]=-1.f;
        memset(v.col,0,sizeof v.col);
        v.col[0][channel]=v.col[0][3]=255;
        memcpy(batch.packed.data()+i*gx::packed_stride(0),&v,gx::packed_stride(0));
    }
    gx::Cmd cmd{};
    cmd.type=gx::CmdType::Draw;
    cmd.count=6;
    batch.cmds.push_back(cmd);
    cmd={};
    auto &c=cmd.copy;
    c.src_w=c.dst_w=640;
    c.src_h=c.dst_h=lines;
    c.dest=dest;
    c.to_xfb=c.clear=c.clear_color=c.clear_alpha=c.clear_z=true;
    c.clear_z_value=0xffffff;
    cmd.type=gx::CmdType::Present;
    batch.cmds.push_back(cmd);
    cmd.type=gx::CmdType::EfbCopy;
    batch.cmds.push_back(cmd);
    return batch;
}

// Each side marker lies entirely outside the old clip interval. A
// horizontal stretch of a finished 4:3 image cannot make either visible.
static gx::Batch marker(float center)
{
    auto b=display(480,0x1000,0);
    auto &s=b.states[0];
    s.viewport[1]=-240.f; // GALE01 uses a negative half-height.
    s.proj[4]=-.1f/(16384.f-.1f);
    s.proj[5]=-.1f;
    for (unsigned i=0;i<4;++i) {
        auto &v=b.verts[i];
        v.pos[0]=center+((i&1) ? .07f : -.07f);
        v.pos[1]=(i&2) ? .3f : -.3f;
        memcpy(b.packed.data()+i*gx::packed_stride(0),&v,gx::packed_stride(0));
    }
    return b;
}

static unsigned read(int x,int y) {
    uint32_t p=0;
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,&p);
    assert(glGetError()==GL_NO_ERROR);
    return p&0xffffff;
}

static void check_borrowed_texture() {
    GLuint image=0;
    glGenTextures(1,&image);
    glBindTexture(GL_TEXTURE_2D,image);
    const uint32_t white=~0u;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&white);
    gx::bind_hd(77,1234,image,1,1,1);
    assert(gx::render_texture_hash(77)==1234);
    gx::Batch retire,empty;
    retire.dead_textures={77};
    assert(!gl_render::submit(retire));
    assert(!gl_render::submit(empty));
    assert(!gx::render_texture_hash(77));
    assert(glIsTexture(image));
    glDeleteTextures(1,&image);
}

static void check_rotating_xfbs() {
    static auto release_tex=glDeleteTextures;
    static auto release_fbo=glDeleteFramebuffers;
    static int textures=0,fbos=0;
    glDeleteTextures=[](GLsizei n,const GLuint *ids) { textures+=n; release_tex(n,ids); };
    glDeleteFramebuffers=[](GLsizei n,const GLuint *ids) { fbos+=n; release_fbo(n,ids); };
    // We already have one split XFB. Eight more must evict the first.
    for (unsigned i=1;i<=8;i++) {
        auto frame=display(240,i*0x100000,1);
        assert(!gl_render::submit(frame));
    }
    assert(textures==1 && fbos==1);
    glDeleteTextures=release_tex;
    glDeleteFramebuffers=release_fbo;
}

// The upper and lower halves are green and blue. Cover the whole display
// in red UI before requesting a capture. Only the GX texture may be read.
static void check_capture(unsigned tex,std::vector<uint32_t> &ui) {
    constexpr int w=480,h=270;
    std::vector<unsigned char> rgb(w*h*3+1,0xa5);
    std::fill(ui.begin(),ui.end(),0xffff0000u);
    gl_display_overlay(ui.data(),0,0,1920,1080);
    assert(read(w/2,h/2)==0xff);
    assert(!gl_display_request_game(1920,1080) && !gl_display_request_game(1280,270));
    assert(gl_display_take_game(rgb.data(),w,h)==-1);

    // Keep the caller's transfer state deliberately non-default.
    GLuint pack;
    glGenBuffers(1,&pack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    glPixelStorei(GL_PACK_ROW_LENGTH,511);
    glPixelStorei(GL_PACK_SKIP_PIXELS,1);
    glPixelStorei(GL_PACK_SKIP_ROWS,2);
    glViewport(3,7,101,43);
    auto check_state=[&] {
        GLint v[4],n;
        glGetIntegerv(GL_VIEWPORT,v);
        assert(v[0]==3 && v[1]==7 && v[2]==101 && v[3]==43);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&n); assert(GLuint(n)==pack);
        glGetIntegerv(GL_PACK_ROW_LENGTH,&n); assert(n==511);
        glGetIntegerv(GL_PACK_SKIP_PIXELS,&n); assert(n==1);
        glGetIntegerv(GL_PACK_SKIP_ROWS,&n); assert(n==2);
    };
    static auto read_pixels=glReadPixels;
    static auto poll=glClientWaitSync;
    static auto map=glMapBufferRange;
    const auto finish=glFinish;
    static GLuint transfer,target;
    static int polls=0,maps=0;
    glFinish=[] { assert(false); };
    glReadPixels=[](GLint x,GLint y,GLsizei w,GLsizei h,GLenum fmt,GLenum type,void *dest) {
        GLint pbo,fbo;
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&fbo);
        assert(pbo && fbo && !dest && ((w==480 && h==270) || (w==1280 && h==720)));
        transfer=pbo;
        target=fbo;
        read_pixels(x,y,w,h,fmt,type,dest);
    };
    glClientWaitSync=[](GLsync fence,GLbitfield flags,GLuint64 timeout) -> GLenum {
        assert(!flags && !timeout);
        if (++polls==1) return GL_TIMEOUT_EXPIRED;
        return poll(fence,flags,timeout);
    };
    glMapBufferRange=[](GLenum t,GLintptr start,GLsizeiptr size,GLbitfield flags) {
        ++maps;
        return map(t,start,size,flags);
    };
    assert(gl_display_request_game(w,h));
    assert(transfer && transfer!=pack && target);
    assert(!gl_display_request_game(w,h));
    assert(gl_display_take_game(rgb.data(),w,h)==0);
    assert(polls==1 && maps==0 && rgb[0]==0xa5);
    check_state();
    int result=0;
    for (int i=0;i<2000 && !result;i++) {
        result=gl_display_take_game(rgb.data(),w,h);
        if (!result) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(result==1 && maps==1 && rgb.back()==0xa5);
    check_state();
    auto color=[&](int x,int y) {
        auto p=rgb.data()+3*(y*w+x);
        return (p[0]<<16)|(p[1]<<8)|p[2];
    };
    for (int y : {1,68,202,268}) {
        for (int x=0;x<w;x++) {
            int expected=(x<60 || x>=420) ? 0 : y<h/2 ? 0x00ff00 : 0x0000ff;
            assert(color(x,y)==expected);
        }
    }
    assert(gl_display_take_game(rgb.data(),w,h)==-1);
    const GLuint used=transfer;
    assert(gl_display_request_game(w,h) && transfer==used);
    gl_display_cancel_game();
    gl_display_cancel_game();
    assert(!glIsBuffer(transfer) && !glIsFramebuffer(target));
    assert(gl_display_take_game(rgb.data(),w,h)==-1 && maps==1);
    assert(gl_display_request_game(w,h));
    assert(gl_display_take_game(rgb.data(),w-1,h)==-1);
    assert(gl_display_take_game(rgb.data(),w,h)==-1 && maps==1);
    check_state();

    // A live picture is copied in strips, at most one for each call.
    constexpr int lw=1280,lh=720;
    std::vector<unsigned char> large(lw*lh*3+1,0xa5);
    assert(gl_display_request_game(lw,lh) && !gl_display_request_game(w,h));
    maps=0;
    result=0;
    for (int i=0;i<2000 && !result;i++) {
        const int before=maps;
        result=gl_display_take_game(large.data(),lw,lh);
        assert(maps-before<=1);
        if (result) break;
        assert(!gl_display_request_game(lw,lh));
        if (maps==before) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(result==1 && maps==6 && large.back()==0xa5);
    check_state();
    for (int y=2;y<lh;y+=y%120==119 ? 1 : 39) for (int x=0;x<lw;x++) {
        auto p=large.data()+3*(y*lw+x);
        const int got=(p[0]<<16)|(p[1]<<8)|p[2];
        if (y>lh/2-3 && y<lh/2+3) continue;
        assert(got==((x<160 || x>=1120) ? 0 : y<lh/2 ? 0x00ff00 : 0x0000ff));
    }
    // Half a picture is dropped cleanly, and the small size works again.
    assert(gl_display_request_game(lw,lh));
    for (int i=0;i<2000 && maps<8;i++) {
        assert(!gl_display_take_game(large.data(),lw,lh));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(maps==8);
    gl_display_cancel_game();
    assert(gl_display_take_game(large.data(),lw,lh)==-1);
    assert(gl_display_request_game(w,h));
    gl_display_cancel_game();
    glReadPixels=read_pixels;
    glClientWaitSync=poll;
    glMapBufferRange=map;
    glFinish=finish;
    glDeleteBuffers(1,&pack);
    glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);
    assert(read(w/2,h/2)==0xff);
    assert(gl_display_swap(ui.data())==0);
    assert(!gl_display_request_game(w,h));
    // Setup uses just the UI surface, even after an earlier game frame.
    assert(gl_display_swap(ui.data())==0);
    assert(!gl_display_request_game(w,h));
    // Leave a pending read so display shutdown exercises cleanup.
    gl_display_game(tex,0,0,0);
    assert(gl_display_request_game(w,h));
}

int main(int argc,char **argv) {
    assert(argc==3 || argc==4);
    const int height=std::atoi(argv[1]);
    assert(gl_display_init(height,60,note)==60);
    assert(!gl_display_request_game(480,270));
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT,viewport);
    const int w=viewport[2],h=viewport[3];
    if (argc==4) {
        assert(height==2160 && gl_render::configure(height,true,argv[2]));
        auto b=display(480,0x1000,0);
        assert(gl_render::submit(b));
        const auto first=gl_render::texture();
        glBindTexture(GL_TEXTURE_2D,first);
        int tw=0,th=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&tw);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&th);
        assert(tw==3840 && th==2376 && gl_render::visible_fraction()*th==2160);
        gl_display_game_region(first,1,0,0,gl_render::visible_fraction());
        assert(read(8,8)==0xff && read(w-9,h-9)==0xff);
        // A second presentation of the same topology shares the indices.
        for (int i=0;i<4;++i) {
            auto &v=b.verts[i];
            v.col[0][0]=0;
            v.col[0][1]=255;
            memcpy(b.packed.data()+i*gx::packed_stride(0),&v,gx::packed_stride(0));
        }
        interp::replay=true;
        assert(gl_render::submit(b));
        interp::replay=false;
        assert(gl_render::texture()!=first);
        gl_display_game_region(gl_render::texture(),1,0,0,gl_render::visible_fraction());
        assert(read(8,8)==0xff00 && read(w-9,h-9)==0xff00);
        // An incomplete clear needs the regular copy so GX retains its image.
        b.cmds[1].copy.clear=b.cmds[2].copy.clear=false;
        assert(gl_render::submit(b));
        assert(gl_render::visible_fraction()==1.f);
        gl_display_game(gl_render::texture(),1,0,0);
        assert(read(w/2,h/2)==0xff00);
        gl_render::shutdown();
        gl_display_shutdown();
        std::puts("Native 4K pass, paired indices and copy fallback passed");
        return 0;
    }
    assert(gl_render::configure(height,false,argv[2]));
    gl_render::set_anisotropy(32);
    const int limit=gl_render::anisotropy_limit();
    assert(limit>=1 && limit<=16);
    auto menu=display(480,0x1000,0);
    menu.states[0].viewport[1]=-240.f;
    assert(!melee::widen(menu) && menu.states[0].proj[0]==1.f);
    auto vs=marker(0);
    vs.states[0].proj[4]=-1.f/29999.f;
    vs.states[0].proj[5]=-30000.f/29999.f;
    assert(melee::widen(vs) && vs.states[0].proj[0]==.75f);
    auto layers=marker(0);
    auto shadow=layers.states.front();
    shadow.viewport[0]=128;
    shadow.viewport[1]=-128;
    layers.states.push_back(shadow);
    auto hud=menu.states[0];
    hud.proj[1]=-.25f;
    layers.states.push_back(hud);
    assert(melee::widen(layers));
    assert(layers.states[1].proj[0]==1.f && layers.states[2].proj[1]==-.1875f);
    assert(layers.states[2].proj[2]==hud.proj[2]);
    for (float x:{-1.2f,.6f,1.2f}) {
        auto frame=marker(x);
        const int px=int(w*(.5f+.375f*x));
        assert(gl_render::submit(frame));
        gl_display_game(gl_render::texture(),0,0,0);
        assert(read(px,h/2)==(x==.6f ? 0xffu : 0u));
        assert(melee::widen(frame));
        assert(gl_render::submit(frame));
        gl_display_game(gl_render::texture(),1,0,0);
        assert(read(px,h/2)==0xff);
        assert(read(px,h/4)==0);
    }
    auto full=display(480,0x1000,0);
    // Contiguous triangle lists can share one draw. A new state ID is
    // a hard barrier, even when the current state data happens to match.
    full.cmds[0].count=3;
    auto second=full.cmds[0];
    second.first=3;
    full.cmds.insert(full.cmds.begin()+1,second);
    full.states.resize(2, full.states[0]);
    full.cmds[1].state=1;
    assert(gl_render::submit(full));
    assert(gl_render::stats().draws==2);
    full.cmds[1].state=0;
    assert(gl_render::submit(full));
    assert(gl_render::stats().draws==1);
    const auto tex=gl_render::texture();
    assert(tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    int fw=0,fh=0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&fw);
    glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&fh);
    assert(fw==height*4/3 && fh==height);
    gl_display_game(tex,0,1,1);
    assert(read(w/2,h/2)==0xff);
    assert(read(w/8-2,h/2)==0 && read(w/8+2,h/2)==0xff);
    assert(read(w-w/8+2,h/2)==0 && read(w-w/8-2,h/2)==0xff);
    std::vector<uint32_t> ui(1920*1080,0xff00ff00);
    gl_display_overlay(ui.data(),0,0,120,120);
    assert(read(11,h-11)==0xff00);
    std::fill(ui.begin(),ui.end(),0x00ffffff);
    gl_display_badge(ui.data(),0,0,120,120);
    assert(read(11,h-11)==0xff00);
    std::fill(ui.begin(),ui.end(),0xff0000ff);
    gl_display_badge(ui.data(),0,0,120,120);
    assert(read(11,h-11)==0xff0000);
    assert(read(11,h/2)==0);
    assert(gl_display_swap(ui.data())==0);

    // Two half-height copies form one XFB. Never publish the first half
    // or damage the previous complete image while the second is missing.
    auto upper=display(240,0x4000,1);
    assert(!gl_render::submit(upper));
    gl_display_game(tex,0,0,0);
    assert(read(w/2,h/2)==0xff);
    auto lower=display(240,0x4000+640*240*2,2);
    assert(gl_render::submit(lower));
    gl_display_game(tex,0,0,0);
    assert(read(w/2,3*h/4)==0xff00);
    assert(read(w/2,h/4)==0xff0000);
    check_capture(tex,ui);
    assert(gl_display_swap(ui.data())==0);
    assert(glGetError()==GL_NO_ERROR);
    check_borrowed_texture();
    if (height==480) check_rotating_xfbs();
    assert(glGetError()==GL_NO_ERROR);
    gl_render::shutdown();
    static auto release_sync=glDeleteSync;
    static unsigned released=0;
    glDeleteSync=[](GLsync fence) { ++released; release_sync(fence); };
    gl_display_shutdown();
    assert(released==1);
    assert(!gl_display_request_game(480,270));
    std::puts("GX frames, aspect ratio, HUD, texture lifetime and async capture passed");
}
