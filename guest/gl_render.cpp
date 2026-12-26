// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_gx.h"
#include "gl_display.h"
#include "gx/render_gl.h"
#include "gx/gl.h"
#include "shader_keys.h"
#ifdef __PROSPERO__
#include "game_config.h"
#endif
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace gl_render {
using namespace gx;
FrameStats work;
FrameStats stats() { return work; }
static GLuint front, output, alternate;
static bool direct;
static float visible=1.f;
static bool check_first_frame;
static unsigned errors;
int anisotropy=1;
static int max_anisotropy=1;

int anisotropy_limit() { return max_anisotropy; }
void set_anisotropy(int factor) {
    int selected=1;
    while (selected<max_anisotropy && selected*2<=factor) selected*=2;
    anisotropy=selected;
}

static int query_anisotropy() {
    GLint major=0,minor=0,count=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    bool supported=major>4 || (major==4 && minor>=6);
    if (!supported && glGetStringi) glGetIntegerv(GL_NUM_EXTENSIONS,&count);
    for (GLint i=0;i<count && !supported;i++) {
        auto ext=reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS,i));
        supported=ext && (!std::strcmp(ext,"GL_EXT_texture_filter_anisotropic") ||
                          !std::strcmp(ext,"GL_ARB_texture_filter_anisotropic"));
    }
    if (!supported || !glGetFloatv || !glSamplerParameterf) return 1;
    GLfloat limit=1;
    glGetFloatv(max_texture_anisotropy,&limit);
    int factor=1;
    while (factor<16 && factor*2<=limit) factor*=2;
    return factor;
}

static void log_file(bool reset, const char *message, va_list args) {
#ifdef __PROSPERO__
    FILE *out=fopen(GCF_DATA_DIR "/gl-gx.log",reset ? "w" : "a");
    if (!out) return;
#else
    FILE *out=stderr;
#endif
    vfprintf(out,message,args);
    fputc('\n',out);
#ifdef __PROSPERO__
    fclose(out);
#endif
}

static void log_start(bool reset, const char *message, ...) {
    va_list args;
    va_start(args,message);
    log_file(reset,message,args);
    va_end(args);
}

void error(const char *message, ...) {
    if (errors++ >= 5) return;
    va_list args;
    va_start(args,message);
    log_file(false,message,args);
    va_end(args);
}

static void end_gx() {
    // The platform's shaders have no GX clip plane outputs.
    glDisable(GL_CLIP_DISTANCE4);
    glDisable(GL_CLIP_DISTANCE5);
    glDisable(GL_DEPTH_CLAMP);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_COLOR_LOGIC_OP);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0,0);
    glBindSampler(1,0);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
}

bool configure(int height, bool widescreen, const char *cache_path) {
    if (front || height<1 || height>2160 || !GLAD_GL_VERSION_3_3 || !glDrawElementsBaseVertex) return false;
    const int h=height;
    const int w=widescreen ? h*16/9 : h*4/3;
    // Preserve the upstream 640x528 EFB space, including PAL and partial
    // display copies. Scale it uniformly, then blit the title's actual
    // display rectangle to the requested presentation texture.
    // Cover the horizontal resolution too. A 2160p wide viewport needs
    // six samples per GX pixel across (3840), while a 4:3 target needs five.
    const int scale=std::clamp(std::max((h+479)/480,(w+639)/640),1,kMaxInternalScale);
    errors=0;
    log_start(true,"GX OpenGL requested %dx%d, EFB scale %d",w,h,scale);
    GLint limit=0, dual=0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
    glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS,&dual);
    if (limit<std::max(w,640*scale) || limit<std::max(h,528*scale) || dual<1) {
        error("Unsupported texture size or dual source blend (%d,%d)",limit,dual);
        return false;
    }
    max_anisotropy=query_anisotropy();
    anisotropy=1;
    log_start(false,"Anisotropic filtering limit %dx",max_anisotropy);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDepthMask(GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&front);
    glBindTexture(GL_TEXTURE_2D,front);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1,&output);
    glBindFramebuffer(GL_FRAMEBUFFER,output);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,front,0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
        error("Incomplete front buffer");
        shutdown();
        return false;
    }
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    render_set_window_size(w,h);
    render_set_output_fbo(output);
    render_set_shader_keys(shader_keys_size ? shader_keys : nullptr,shader_keys_size);
    render_set_shader_cache(cache_path);
    render_set_async_shaders(false);
    render_set_shader_cache_deferred(true);
    render_init(scale);
    int done=0,total=0;
    if (!errors) render_shader_cache_step(1e30,&done,&total);
    if (!errors && done && done==total) prime_programs();
    end_gx();
    const GLenum result=glGetError();
    if (result || done!=total) error("GX init error 0x%x, warmed %d/%d",result,done,total);
    if (errors) {
        shutdown();
        return false;
    }
    log_start(false,"GX ready %dx%d, warmed %d shader variants",w,h,done);
    check_first_frame=true;
    return true;
}

bool submit(Batch &batch) {
    work={};
    if (!front) return false;
    const auto before=present_count();
    glEnable(GL_CLIP_DISTANCE4);
    glEnable(GL_CLIP_DISTANCE5);
    glEnable(GL_DEPTH_CLAMP);
    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    direct=false;
    render_execute(batch);
    if (before!=present_count()) visible=direct ? 480.f/528.f : 1.f;
    end_gx();
    if (check_first_frame) {
        check_first_frame=false;
        const GLenum result=glGetError();
        if (result) error("GX frame error 0x%x",result);
    }
    return before!=present_count();
}

// Full, clearing presents can transfer ownership of the color surface.
// The original depth attachment and the next clear stay with GX.
bool take_frame(unsigned fbo,unsigned &texture,unsigned width,unsigned height)
{
    if (!width || !height) return false;
    if (!alternate) {
        glGenTextures(1,&alternate);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,alternate);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D,0);
        if (glGetError()!=GL_NO_ERROR) {
            glDeleteTextures(1,&alternate);
            alternate=0;
            return false;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,alternate,0);
    std::swap(texture,alternate);
    direct=true;
    return true;
}

unsigned texture() { return visible<1.f ? alternate : front; }
float visible_fraction() { return visible; }

void shutdown() {
    // One renderer per process. EGL reclaims the other GX-owned objects
    // when the platform destroys its context.
    render_set_output_fbo(0);
    if (output) glDeleteFramebuffers(1,&output);
    if (front) glDeleteTextures(1,&front);
    if (alternate) glDeleteTextures(1,&alternate);
    output=front=alternate=0;
    visible=1.f;
    max_anisotropy=anisotropy=1;
}
}
