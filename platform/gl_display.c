// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_display.h"
#include <glad/gl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#ifdef __PROSPERO__
#include <ps5_opengl_display_modes.h>
#endif
#include <stdlib.h>
#include <string.h>

enum { UI_W=1920, UI_H=1080, SHOT_W=480, SHOT_H=270, LIVE_W=1280, LIVE_H=720 };
typedef struct {
    GLuint fbo,color,buffer;
    GLsync fence;
    int width,height,pending;
} GameReadback;

static struct {
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
    int width,height,hz,ready,game,wide,aa,sharp;
    GLuint program,plain,vao,ui,linear,scene;
    GameReadback readback;
    struct {
        GLuint program;
        int tried;
        void (GLAD_API_PTR *dispatch)(GLuint,GLuint,GLuint);
        void (GLAD_API_PTR *barrier)(GLbitfield);
    } copy;
    void (GLAD_API_PTR *storage)(GLenum,GLsizei,GLenum,GLsizei,GLsizei);
    GLint mode,filter,picture,span;
    PictureFactors factors;
    float visible_height;
    int picture_dirty;
    uint32_t *ui_copy;
    void (*record)(const char *,int);
} g;

static const char vertex[] =
    "#version 330 core\n"
    "out vec2 uv; void main(){"
    "vec2 a=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
    "uv=a; gl_Position=vec4(2.*a-1.,0.,1.);}";

/* Mode 0 samples the bottom-up GX front buffer. Mode 1 draws the
 * top-down BGRA UI surface, uploaded as RGBA bytes. Mode 2 reverses
 * the GX image vertically so readback starts with the top row. */
static const char fragment[] =
    "#version 330 core\n"
    "in vec2 uv; out vec4 color; uniform sampler2D img;"
    "uniform int mode; uniform vec3 filters; uniform vec3 picture;"
    "float delta(vec3 a,vec3 b){return abs(dot(a-b,vec3(1,2,1)));}"
    "void main(){"
    "vec2 p=vec2(uv.x,mode==0?uv.y:1.-uv.y);"
    "if(mode==0 || mode==2) p.y=1.-(1.-p.y)*filters.z;"
    "vec4 sampleColor=texture(img,p);vec3 c=sampleColor.rgb;"
    "if(mode==3){if(sampleColor.a<0.5)discard;color=vec4(c.bgr,1);return;}"
    "if(mode==1){color=vec4(c.bgr,1);return;}"
    "if(filters.x+filters.y>0.){"
    "vec2 d=1./vec2(textureSize(img,0));"
    "vec3 l=texture(img,p-vec2(d.x,0)).rgb,r=texture(img,p+vec2(d.x,0)).rgb;"
    "vec3 b=texture(img,p-vec2(0,d.y)).rgb,t=texture(img,p+vec2(0,d.y)).rgb;"
    "vec3 avg=(l+r+b+t)*0.25;"
    "float edge=min(max(delta(c,l),delta(c,r)),max(delta(c,b),delta(c,t)));"
    "if(filters.x>0. && edge>(filters.x==1.?168.:96.)/255.)"
    "c=mix(c,avg,filters.x*.25);"
    "else c+=clamp(c-avg,-32./255.,32./255.)*(filters.y*.25);"
    "}"
    /* Match src/picture.h. Preserve the original path at neutral and
     * apply the adjustment after edge filtering, before port overlays. */
    "if(any(notEqual(picture,vec3(0.)))){"
    "c=clamp(c,0.,1.);"
    "float y=dot(c,vec3(.2126,.7152,.0722));"
    "c=clamp(c+(c-y)*picture.z,0.,1.);"
    "c+=picture.y*(2.*c-1.)*c*(1.-c);"
    "c+=picture.x*c*(1.-c);"
    "}"
    "color=vec4(c,1);}";

// With neutral picture controls, map the visible rectangle at the
// vertices. Keep the full shader for the UI, readback and optional filters.
static const char copy_vertex[] =
    "#version 330 core\n"
    "out vec2 uv; uniform float span; void main(){"
    "vec2 a=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
    "uv=vec2(a.x,1.-(1.-a.y)*span); gl_Position=vec4(2.*a-1.,0.,1.);}";
static const char copy_fragment[] =
    "#version 330 core\n"
    "in vec2 uv; out vec4 color; uniform sampler2D img;"
    "void main(){color=vec4(texture(img,uv).rgb,1.);}";

static int link_program(GLuint *out,const char *vs,const char *fs)
{
    *out=glCreateProgram();
    const char *code[]={vs,fs};
    GLint ok=0;
    for (int i=0;i<2;++i) {
        GLuint sh=glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(sh,1,&code[i],NULL);
        glCompileShader(sh);
        glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            char info[512]={0};
            glGetShaderInfoLog(sh,sizeof info,NULL,info);
            g.record(info,i);
            glDeleteShader(sh);
            return 0;
        }
        glAttachShader(*out,sh);
        glDeleteShader(sh);
    }
    glLinkProgram(*out);
    glGetProgramiv(*out,GL_LINK_STATUS,&ok);
    return ok;
}

static void panel_storage(int width,int height,const uint32_t *initial)
{
    if (gl_display_sample_storage(1,width,height,0)) {
        if (initial)
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,initial);
    } else glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,initial);
}

static int program(void)
{
    if (!link_program(&g.program,vertex,fragment)) return 0;
    if (link_program(&g.plain,copy_vertex,copy_fragment))
        g.span=glGetUniformLocation(g.plain,"span");
    else g.plain=0;
    g.mode=glGetUniformLocation(g.program,"mode");
    g.filter=glGetUniformLocation(g.program,"filters");
    g.picture=glGetUniformLocation(g.program,"picture");
    glGenVertexArrays(1,&g.vao);
    glGenSamplers(1,&g.linear);
    glSamplerParameteri(g.linear,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glSamplerParameteri(g.linear,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glSamplerParameteri(g.linear,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glSamplerParameteri(g.linear,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenTextures(1,&g.ui);
    glBindTexture(GL_TEXTURE_2D,g.ui);
    g.ui_copy=calloc(UI_W*UI_H,sizeof *g.ui_copy);
    panel_storage(UI_W,UI_H,g.ui_copy);
    return glGetError()==GL_NO_ERROR;
}

void gl_display_shutdown(void)
{
    gl_display_cancel_game();
    if (g.display!=EGL_NO_DISPLAY) {
        eglMakeCurrent(g.display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if (g.context!=EGL_NO_CONTEXT) eglDestroyContext(g.display,g.context);
        if (g.surface!=EGL_NO_SURFACE) eglDestroySurface(g.display,g.surface);
        eglTerminate(g.display);
    }
    free(g.ui_copy);
    memset(&g,0,sizeof g);
}

int gl_display_init(int height,int cap,void (*log)(const char *,int))
{
    EGLint w=height>=2160 ? 3840 : height>=1440 ? 2560 : UI_W;
    EGLint h=w*9/16,hz=cap>=120 ? 120 : 60;
    const EGLint attrs[]={
#ifdef __PROSPERO__
        EGL_SURFACE_TYPE,EGL_WINDOW_BIT,
#else
        EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,
#endif
        EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,
        EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint profile[]={EGL_CONTEXT_MAJOR_VERSION_KHR,3,EGL_CONTEXT_MINOR_VERSION_KHR,3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,EGL_NONE};
    EGLConfig config;
    EGLint count=0;
    g.record=log;
    log("OpenGL requested height",h);
    g.display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g.display==EGL_NO_DISPLAY) goto error;
#ifdef __PROSPERO__
    if (!eglSetDisplayModePS5(g.display,w,h) || !eglSetDisplayRefreshPS5(g.display,hz)) goto error;
#endif
    if (!eglInitialize(g.display,NULL,NULL) || !eglBindAPI(EGL_OPENGL_API) ||
        !eglChooseConfig(g.display,attrs,&config,1,&count) || count!=1) goto error;
    log("EGL initialized",0);
#ifdef __PROSPERO__
    g.surface=eglCreateWindowSurface(g.display,config,(EGLNativeWindowType)0,NULL);
#else
    const EGLint size[]={EGL_WIDTH,w,EGL_HEIGHT,h,EGL_NONE};
    g.surface=eglCreatePbufferSurface(g.display,config,size);
#endif
    if (g.surface==EGL_NO_SURFACE) goto error;
    g.context=eglCreateContext(g.display,config,EGL_NO_CONTEXT,profile);
    if (g.context==EGL_NO_CONTEXT || !eglMakeCurrent(g.display,g.surface,g.surface,g.context) ||
        !eglQuerySurface(g.display,g.surface,EGL_WIDTH,&g.width) ||
        !eglQuerySurface(g.display,g.surface,EGL_HEIGHT,&g.height)) goto error;
    log("EGL surface width",g.width);
    log("EGL surface height",g.height);
    if (!gladLoadGL((GLADloadfunc)eglGetProcAddress) || !GLAD_GL_VERSION_3_3) goto error;
    log((const char *)glGetString(GL_RENDERER),0);
    log((const char *)glGetString(GL_VERSION),0);
    GLint major=0,minor=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    if (major>4 || (major==4 && minor>=2))
        g.storage=(void (GLAD_API_PTR *)(GLenum,GLsizei,GLenum,GLsizei,GLsizei))
                  eglGetProcAddress("glTexStorage2D");
    if (!program()) goto error;
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!eglSwapInterval(g.display,1) || !eglSwapBuffers(g.display,g.surface)) goto error;
#ifdef __PROSPERO__
    if (!eglGetDisplayModePS5(g.display,&w,&h,&hz)) goto error;
#endif
    log("OpenGL scanout width",w);
    log("OpenGL scanout height",h);
    log("OpenGL refresh",hz);
    g.hz=hz;
    g.ready=1;
    return hz;
error:
    log("EGL/GL initialization failed",eglGetError());
    gl_display_shutdown();
    return 0;
}

int gl_display_active(void) { return g.ready; }

#ifdef __PROSPERO__
/* Mesa normally requests renderable storage even for textures that the
 * game only samples. Restrict this hint to the exact immutable allocation
 * on the calling thread. Other GL resources retain the normal layout. */
static _Thread_local struct { unsigned levels, width, height; } sampled;
int gcf_sampled_image(unsigned levels,unsigned width,unsigned height)
{
    return levels && sampled.levels==levels && sampled.width==width && sampled.height==height;
}
#endif

int gl_display_sample_storage(int levels,int width,int height,int bc7)
{
    if (!g.storage || width<1 || height<1 || levels<1 || levels>31 ||
        !((width|height)>>(levels-1))) return 0;
#ifdef __PROSPERO__
    sampled.width=width;
    sampled.height=height;
    sampled.levels=levels;
#endif
    g.storage(GL_TEXTURE_2D,levels,bc7 ? 0x8e8c /* RGBA BPTC UNORM */ : GL_RGBA8,width,height);
#ifdef __PROSPERO__
    sampled.levels=0;
#endif
    return 1;
}
int gl_display_refresh(void) { return g.ready ? g.hz : 0; }

static int begin(GLuint texture, int mode)
{
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_COLOR_LOGIC_OP);
    glDisable(GL_CLIP_DISTANCE0+4);
    glDisable(GL_CLIP_DISTANCE0+5);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glBindVertexArray(g.vao);
    int plain=mode==0 && g.plain && !g.aa && !g.sharp && !g.factors.brightness &&
              !g.factors.contrast && !g.factors.saturation;
    glUseProgram(plain ? g.plain : g.program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,texture);
    glBindSampler(0,g.linear);
    if (plain) {
        glUniform1f(g.span,g.visible_height);
        return 1;
    }
    glUniform1i(g.mode,mode);
    glUniform3f(g.filter,(float)g.aa,(float)g.sharp,g.visible_height);
    return 0;
}

void gl_display_picture(Picture picture)
{
    PictureFactors f=picture_factors(picture);
    if (f.brightness!=g.factors.brightness || f.contrast!=g.factors.contrast ||
        f.saturation!=g.factors.saturation) {
        g.factors=f;
        g.picture_dirty=1;
    }
}

static void draw_scene(int width,int height,int mode)
{
    int plain=begin(g.scene,mode);
    if (!plain && g.picture_dirty) {
        glUniform3f(g.picture,g.factors.brightness,g.factors.contrast,g.factors.saturation);
        g.picture_dirty=0;
    }
    /* The original console signal is 4:3. An adapter that supplies
     * true anamorphic content can request a full 16:9 viewport. */
    int dx=g.wide ? 0 : width/8;
    if (dx) {
        glClearColor(0,0,0,1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glViewport(dx,0,width-2*dx,height);
    // The console driver rasterizes the oversized blit triangle past the
    // right edge of a sub-viewport. Constrain both scanout and readback.
    if (dx) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(dx,0,width-2*dx,height);
    }
    glDrawArrays(GL_TRIANGLES,0,3);
    if (dx) glDisable(GL_SCISSOR_TEST);
    glBindSampler(0,0);
}

void gl_display_game(unsigned tex,int wide,int aa,int sharp)
{
    gl_display_game_region(tex,wide,aa,sharp,1.f);
}

void gl_display_game_region(unsigned tex,int wide,int aa,int sharp,float visible_height)
{
    if (!g.ready || !tex) return;
    g.visible_height=visible_height;
    g.game=1;
    g.scene=tex;
    g.wide=wide;
    g.aa=aa;
    g.sharp=sharp;
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    draw_scene(g.width,g.height,0);
}

static void overlay(const uint32_t *pixels,int x,int y,int w,int h,int mode)
{
    if (!g.ready || !g.game || !pixels || x<0 || y<0 || w<=0 || h<=0 ||
        w>UI_W-x || h>UI_H-y) return;
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    begin(g.ui,mode);
    // Updating the texture after sampling it can serialize the driver.
    // Counters are redrawn every refresh, but usually change only twice
    // per second. Keep a CPU mirror so overlapping panels also stay valid.
    int first=y,last=y+h;
    if (g.ui_copy) {
        while (first<last && !memcmp(g.ui_copy+first*UI_W+x,pixels+first*UI_W+x,w*4)) ++first;
        while (first<last && !memcmp(g.ui_copy+(last-1)*UI_W+x,pixels+(last-1)*UI_W+x,w*4)) --last;
        for (int i=first;i<last;++i) memcpy(g.ui_copy+i*UI_W+x,pixels+i*UI_W+x,w*4);
    }
    if (first<last) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,UI_W);
        glTexSubImage2D(GL_TEXTURE_2D,0,x,first,w,last-first,GL_RGBA,GL_UNSIGNED_BYTE,pixels+first*UI_W+x);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glViewport(0,0,g.width,g.height);
    glEnable(GL_SCISSOR_TEST);
    int x0=x*g.width/UI_W,x1=(x+w)*g.width/UI_W;
    int y0=y*g.height/UI_H,y1=(y+h)*g.height/UI_H;
    glScissor(x0,g.height-y1,x1-x0,y1-y0);
    glDrawArrays(GL_TRIANGLES,0,3);
    glDisable(GL_SCISSOR_TEST);
    glBindSampler(0,0);
}

void gl_display_overlay(const uint32_t *pixels,int x,int y,int w,int h)
{
    overlay(pixels,x,y,w,h,1);
}

void gl_display_badge(const uint32_t *pixels,int x,int y,int w,int h)
{
    overlay(pixels,x,y,w,h,3);
}

int gl_display_swap(const uint32_t *pixels)
{
    if (!g.game) {
        /* Setup and boot errors use the full UI surface. */
        g.game=1;
        gl_display_overlay(pixels,0,0,UI_W,UI_H);
    }
    g.game=0;
    g.scene=0;
    if (!eglSwapBuffers(g.display,g.surface)) {
        g.record("eglSwapBuffers failed",eglGetError());
        return -1;
    }
    return 0;
}

/* The bundled loader stops at OpenGL 3.3. These come from 4.3. */
enum { COMPUTE_SHADER=0x91B9, STORAGE_BUFFER=0x90D2, BUFFER_BARRIER=0x0200, COPY_SLOT=7 };
static const char copy_source[] =
    "#version 430 core\n"
    "layout(local_size_x=8,local_size_y=8) in;"
    "layout(binding=0) uniform sampler2D img;"
    "layout(std430,binding=7) writeonly buffer Copy{uint pixels[];};"
    "void main(){"
    "ivec2 size=textureSize(img,0),p=ivec2(gl_GlobalInvocationID.xy);"
    "if(p.x<size.x && p.y<size.y)"
    "pixels[p.y*size.x+p.x]=packUnorm4x8(texelFetch(img,p,0));}";

/* On the PS5 glReadPixels waits for the GPU even with a pack buffer, which
 * cost 13 ms of a frame. A compute shader only queues the same copy. */
static int copy_ready(void)
{
    if (g.copy.tried) return g.copy.program!=0;
    g.copy.tried=1;
    GLint major=0,minor=0,ok=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    if (major*10+minor<43) return 0;
    g.copy.dispatch=(void (GLAD_API_PTR *)(GLuint,GLuint,GLuint))eglGetProcAddress("glDispatchCompute");
    g.copy.barrier=(void (GLAD_API_PTR *)(GLbitfield))eglGetProcAddress("glMemoryBarrier");
    if (!g.copy.dispatch || !g.copy.barrier) return 0;
    const char *code=copy_source;
    GLuint shader=glCreateShader(COMPUTE_SHADER),program=glCreateProgram();
    glShaderSource(shader,1,&code,NULL);
    glCompileShader(shader);
    glAttachShader(program,shader);
    glLinkProgram(program);
    glDeleteShader(shader);
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if (ok) g.copy.program=program;
    else glDeleteProgram(program);
    while (glGetError()!=GL_NO_ERROR) {}
    return ok;
}

static void copy_game(const GameReadback *r)
{
    GLint program,active,texture,sampler,storage;
    glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(STORAGE_BUFFER+1,&storage); /* the general binding */
    glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
    glGetIntegerv(GL_SAMPLER_BINDING,&sampler);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glBindSampler(0,0);
    glBindTexture(GL_TEXTURE_2D,r->color);
    glUseProgram(g.copy.program);
    glBindBufferBase(STORAGE_BUFFER,COPY_SLOT,r->buffer);
    g.copy.dispatch((GLuint)(r->width+7)/8,(GLuint)(r->height+7)/8,1);
    g.copy.barrier(BUFFER_BARRIER);
    glBindBufferBase(STORAGE_BUFFER,COPY_SLOT,0);
    glBindBuffer(STORAGE_BUFFER,(GLuint)storage);
    glUseProgram((GLuint)program);
    glBindTexture(GL_TEXTURE_2D,(GLuint)texture);
    glBindSampler(0,(GLuint)sampler);
    glActiveTexture((GLenum)active);
}

void gl_display_cancel_game(void)
{
    GameReadback *r=&g.readback;
    /* Deleting queued GL objects is safe without waiting on the fence.
     * In particular, a canceled request must never reach the next caller. */
    if (r->fence) glDeleteSync(r->fence);
    if (r->fbo) glDeleteFramebuffers(1,&r->fbo);
    if (r->color) glDeleteTextures(1,&r->color);
    if (r->buffer) glDeleteBuffers(1,&r->buffer);
    *r=(GameReadback){0};
}

int gl_display_request_game(int width,int height)
{
    GameReadback *r=&g.readback;
    if (!g.ready || !g.game || !g.scene || r->pending ||
        ((width!=SHOT_W || height!=SHOT_H) && (width!=LIVE_W || height!=LIVE_H)) ||
        !glFenceSync || !glClientWaitSync || !glDeleteSync || !glMapBufferRange ||
        !glUnmapBuffer || !glFlush || !glIsTexture || !glIsTexture(g.scene)) return 0;
    if (r->width!=width || r->height!=height) gl_display_cancel_game();

    const int compute=copy_ready();
    GLint draw,read,pack,viewport[4],row,skip_x,skip_y;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
    glGetIntegerv(GL_VIEWPORT,viewport);
    glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&skip_x);
    glGetIntegerv(GL_PACK_SKIP_ROWS,&skip_y);
    int ok=0;
    if (!r->fbo) {
        glGenFramebuffers(1,&r->fbo);
        glGenTextures(1,&r->color);
        glGenBuffers(1,&r->buffer);
        if (!r->fbo || !r->color || !r->buffer) goto restore;
        GLint bound,unpack;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpack);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glBindTexture(GL_TEXTURE_2D,r->color);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
        glBindTexture(GL_TEXTURE_2D,(GLuint)bound);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)unpack);
        glBindFramebuffer(GL_FRAMEBUFFER,r->fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,r->color,0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,r->buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER,width*height*4,NULL,GL_STREAM_READ);
        r->width=width;
        r->height=height;
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER,r->fbo);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,r->buffer);
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE ||
        glGetError()!=GL_NO_ERROR) goto restore;

    /* Render directly from the current GX texture into a private target.
     * Neither the setup screen nor composited port UI is ever a source. */
    draw_scene(width,height,2);
    if (compute) copy_game(r);
    else {
        glPixelStorei(GL_PACK_ROW_LENGTH,0);
        glPixelStorei(GL_PACK_SKIP_PIXELS,0);
        glPixelStorei(GL_PACK_SKIP_ROWS,0);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    }
    r->fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    ok=r->fence && glGetError()==GL_NO_ERROR;
    r->pending=ok;
    if (ok) glFlush();
restore:
    glPixelStorei(GL_PACK_ROW_LENGTH,row);
    glPixelStorei(GL_PACK_SKIP_PIXELS,skip_x);
    glPixelStorei(GL_PACK_SKIP_ROWS,skip_y);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    if (!ok) gl_display_cancel_game();
    return ok;
}

int gl_display_take_game(unsigned char *rgb,int width,int height)
{
    GameReadback *r=&g.readback;
    if (!r->pending) return -1;
    if (!rgb || width!=r->width || height!=r->height) goto failed;
    if (r->fence) {
        GLenum state=glClientWaitSync(r->fence,0,0);
        if (state==GL_TIMEOUT_EXPIRED) return 0;
        if (state!=GL_ALREADY_SIGNALED && state!=GL_CONDITION_SATISFIED) goto failed;
        glDeleteSync(r->fence);
        r->fence=NULL;
    }
    GLint pack;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,r->buffer);
    const int count=width*height;
    const unsigned char *src=glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,count*4,GL_MAP_READ_BIT);
    if (src) {
        /* The shader already inverted Y. Drop the alpha byte here so the
         * GPU reads its native four-byte format into the transfer buffer. */
        for (int i=0;i<count;i++) {
            rgb[3*i]=src[4*i];
            rgb[3*i+1]=src[4*i+1];
            rgb[3*i+2]=src[4*i+2];
        }
    }
    int ok=src && glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    if (ok) {
        r->pending=0;
        return 1;
    }
failed:
    gl_display_cancel_game();
    return -1;
}
