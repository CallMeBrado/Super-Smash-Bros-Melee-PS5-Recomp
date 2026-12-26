// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end Pulse smoke test. Boot the generated disc through the real bridge
// and read the composited EGL pbuffer before each swap.
#include "gl_display.h"
#include "guest.h"
#include <glad/gl.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;
using Frame=std::vector<unsigned char>;
constexpr int height=480;

void note(const char *key,int n) { std::fprintf(stderr,"%s %d\n",key,n); }

bool colorful(const Frame &rgb) {
    // Reject uninitialized black, grayscale and a few noisy pixels.
    size_t count=0;
    for (size_t i=0;i<rgb.size();i+=3) {
        auto [lo,hi]=std::minmax({rgb[i],rgb[i+1],rgb[i+2]});
        if (hi-lo>=24 && ++count>=rgb.size()/300) return true;
    }
    return false;
}

bool changed(const Frame &a,const Frame &b) {
    size_t count=0;
    for (size_t i=0;i<a.size();i+=3)
        if ((a[i]!=b[i] || a[i+1]!=b[i+1] || a[i+2]!=b[i+2]) &&
            ++count>=a.size()/3000) return true;
    return false;
}

bool dump(const char *path,const Frame &rgb,int w,int h) {
    FILE *f=std::fopen(path,"wb");
    if (!f) return false;
    bool ok=std::fprintf(f,"P6\n%d %d\n255\n",w,h)>0;
    // GL rows are bottom-up, while PPM starts at the top left.
    for (int y=h-1;ok && y>=0;--y)
        ok=std::fwrite(rgb.data()+3*w*y,3*w,1,f)==1;
    return std::fclose(f)==0 && ok;
}

bool run(const char *image,const char *dir,const char *capture) {
    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT,viewport);
    const int w=viewport[2],h=viewport[3];
    if (w<=0 || h<=0) return false;
    guest_options(0,15,100,0,1);
    int boot=guest_boot(image,dir,height,0,1);
    if (boot<0) {
        note("guest_boot failed",boot);
        return false;
    }
    AppPad pads[4]={{0,128,128,128,128,0,0,1}};
    std::vector<uint32_t> ui(1920*1080);
    Frame rgb(size_t(w)*h*3);
    std::vector<Frame> accepted;
    unsigned presented=0;
    auto deadline=std::chrono::steady_clock::now()+15s;
    while (std::chrono::steady_clock::now()<deadline) {
        guest_update(pads,ui.data(),1920,0,0);
        if (presented!=guest_presented()) {
            presented=guest_presented();
            glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
            glPixelStorei(GL_PACK_ALIGNMENT,1);
            glPixelStorei(GL_PACK_ROW_LENGTH,0);
            glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());
            if (colorful(rgb) && std::all_of(accepted.begin(),accepted.end(),
                [&](const Frame &other) { return changed(rgb,other); }))
                accepted.push_back(rgb);
        }
        if (gl_display_swap(ui.data())<0) return false;
        if (GLenum err=glGetError()) {
            note("OpenGL error",err);
            return false;
        }
        if (accepted.size()==3) {
            if (capture && !dump(capture,rgb,w,h)) {
                std::fprintf(stderr,"Could not write %s\n",capture);
                return false;
            }
            std::printf("Pulse passed with 3 distinct colorful frames in %u GX presentations (%dx%d)\n",
                        presented,w,h);
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    std::fprintf(stderr,"Pulse timed out after %u GX presentations, %zu distinct colorful frames\n",
                 presented,accepted.size());
    return false;
}
}

int main(int argc,char **argv) {
    if (argc<3 || argc>4) {
        std::fprintf(stderr,"usage: %s pulse.iso data-directory [frame.ppm]\n",argv[0]);
        return 2;
    }
    alarm(30); // Also bound a stalled boot, driver or shutdown.
    setenv("EGL_PLATFORM","surfaceless",1);
    setenv("MESA_SHADER_CACHE_DISABLE","true",1);
    if (!gl_display_init(height,60,note)) return 1;
    bool ok=run(argv[1],argv[2],argv[3]);
    guest_shutdown();
    gl_display_shutdown();
    // As in gcn-recomp, avoid racing detached guest threads in global destructors.
    std::fflush(nullptr);
    std::_Exit(ok ? 0 : 1);
}
