// SPDX-License-Identifier: GPL-3.0-or-later
// Headless Linux bring-up. Counts complete guest GX frames, not repeated
// compositor swaps. Host frame intervals include emulation and display work.
#include "guest.h"
#include "gl_display.h"
#include "platform.h"
#include "setup.h"
#include <glad/gl.h>
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <thread>
#include <vector>

namespace gx { size_t queue_depth(); }
void debug_dump_threads();
void debug_sampler_start();

namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
using std::chrono::duration;
using std::chrono::milliseconds;
using std::chrono::seconds;
constexpr AppPad neutral={0,128,128,128,128,0,0,1};
struct Event { unsigned ms; AppPad pad; };
struct Options {
    unsigned seconds=0, height=480;
    bool sample=false,wide=true;
    std::vector<Event> input;
    std::vector<unsigned> snapshots;
};

bool number(std::string_view token,unsigned &n,int base=10) {
    if (base==16 && (token.starts_with("0x") || token.starts_with("0X")))
        token.remove_prefix(2);
    auto end=token.data()+token.size();
    auto r=std::from_chars(token.data(),end,n,base);
    return r.ec==std::errc{} && r.ptr==end;
}

// A row holds P1 until the next row. Time is wall milliseconds from the
// first GX presentation. Omitted axes return to neutral. '#' starts a comment.
//   1000 0x0008    # Options / Start
//   1150 0         # release
//   2000 0x4000 255 128 128 128 0 0   # Cross and right
bool read_script(const char *path,std::vector<Event> &events) {
    std::ifstream in(path);
    if (!in) { std::perror(path); return false; }
    std::string line;
    unsigned row=0;
    while (std::getline(in,line)) {
        ++row;
        std::istringstream words(line.substr(0,line.find('#')));
        std::string token;
        if (!(words>>token)) continue;
        Event e{0,neutral};
        bool ok=number(token,e.ms) && (events.empty() || events.back().ms<e.ms)
                && (words>>token) && number(token,e.pad.buttons,16) && e.pad.buttons<=0xffff;
        if (ok && (words>>token)) {
            for (auto p:{&e.pad.lx,&e.pad.ly,&e.pad.rx,&e.pad.ry,&e.pad.l2,&e.pad.r2}) {
                unsigned v;
                if ((p!=&e.pad.lx && !(words>>token)) || !number(token,v) || v>255) {
                    ok=false;
                    break;
                }
                *p=static_cast<uint8_t>(v);
            }
            if (words>>token) ok=false;
        }
        if (!ok) {
            std::fprintf(stderr,"%s:%u expected increasing ms, hex buttons, optionally six axes\n",path,row);
            return false;
        }
        events.push_back(e);
    }
    return in.eof();
}

bool parse(int argc,char **argv,Options &o) {
    if (argc<4 || !number(argv[3],o.seconds) || o.seconds<1 || o.seconds>3600) return false;
    int i=4;
    if (i<argc && argv[i][0]!='-' && !number(argv[i++],o.height)) return false;
    if (o.height<480 || o.height>2160) return false;
    while (i<argc) {
        std::string_view opt=argv[i++];
        if (opt=="--standard") { o.wide=false; continue; }
        if (opt=="--sample") { o.sample=true; continue; }
        if (i==argc) return false;
        const char *arg=argv[i++];
        if (opt=="--input") {
            if (!read_script(arg,o.input)) return false;
        } else if (opt=="--snapshots") {
            std::string_view list=arg;
            for (;;) {
                size_t comma=list.find(',');
                unsigned s;
                if (!number(list.substr(0,comma),s) || s>=o.seconds ||
                    (!o.snapshots.empty() && o.snapshots.back()>=s)) return false;
                o.snapshots.push_back(s);
                if (comma==list.npos) break;
                list.remove_prefix(comma+1);
            }
        } else return false;
    }
    return true;
}

struct Snapshot {
    static constexpr int w=480,h=270;
    size_t index=0;
    bool pending=false;
    std::vector<unsigned char> rgb;
    void request(const Options &o,Clock::duration elapsed) {
        if (pending || index>=o.snapshots.size() || elapsed<seconds(o.snapshots[index])) return;
        if (!gl_display_request_game(w,h)) {
            std::fprintf(stderr,"Snapshot %u rejected\n",o.snapshots[index++]);
            return;
        }
        pending=true;
    }
    void poll(const Options &o,const char *dir) {
        if (!pending) return;
        rgb.resize(w*h*3);
        int rc=gl_display_take_game(rgb.data(),w,h);
        if (!rc) return;
        pending=false;
        unsigned when=o.snapshots[index++];
        std::string path=std::string(dir)+"/frame-"+std::to_string(when)+".ppm";
        FILE *file=rc>0 ? std::fopen(path.c_str(),"wb") : nullptr;
        bool ok=file && std::fprintf(file,"P6\n%d %d\n255\n",w,h)>0 &&
                std::fwrite(rgb.data(),1,rgb.size(),file)==rgb.size();
        if (file && std::fclose(file)) ok=false;
        std::fprintf(stderr,"Snapshot %s %s\n",path.c_str(),ok?"saved":"failed");
    }
};

double secs(Clock::duration d) { return duration<double>(d).count(); }

void stats(const char *label,double elapsed,double span,unsigned frames,unsigned vi,
           unsigned total,std::vector<double> &times,double gap) {
    std::sort(times.begin(),times.end());
    auto pct=[&](size_t p){ return times.empty()?0.:times[(p*times.size()+99)/100-1]; };
    std::printf("%s t=%.3f frames=%u gx_fps=%.2f vi_hz=%.2f total=%u "
                "p50_ms=%.2f p95_ms=%.2f p99_ms=%.2f max_ms=%.2f since_gx_ms=%.2f\n",
                label,elapsed,frames,frames/span,vi/span,total,
                pct(50),pct(95),pct(99),pct(100),gap);
}

void note(const char *s,int n) { std::fprintf(stderr,"%s %d\n",s,n); }

bool run(const Options &o,const char *image,const char *dir) {
    std::vector<uint32_t> ui(1920*1080);
    AppPad pads[4]={neutral};
    size_t event=0;
    Snapshot shot;
    std::vector<double> all,window;
    all.reserve(o.seconds*65);
    window.reserve(128);
    guest_options(0,15,100,o.wide,1);
    guest_set_pads(pads);
    std::printf("host render=%up duration=%us mode=%s\n",o.height,o.seconds,
                o.sample || !o.snapshots.empty() ? "diagnostic":"timed");
    const auto start=Clock::now(),until=start+seconds(o.seconds);
    int boot=guest_boot(image,dir,o.height,o.wide,1);
    if (boot<0) { note("guest_boot failed",boot); return false; }
    std::printf("boot t=%.3f audio=%d\n",secs(Clock::now()-start),boot);
    if (o.sample) debug_sampler_start();
    auto first=start,last=start,mark=start;
    unsigned presented=0,last_gx=0,last_vi=0;
    while (Clock::now()<until) {
        const auto now=Clock::now();
        while (presented && event<o.input.size() && now-first>=milliseconds(o.input[event].ms)) {
            pads[0]=o.input[event++].pad;
            guest_set_pads(pads);
        }
        shot.poll(o,dir);
        // The host pbuffer has no display pacing. Skip the expensive repeated
        // blit of an old frame while the guest is waiting for its next VI.
        if (gx::queue_depth()) {
            guest_update(pads,ui.data(),1920,0,0);
            const unsigned n=guest_presented();
            if (n!=presented) {
                shot.request(o,Clock::now()-start);
                if (gl_display_swap(ui.data())<0) return false;
                auto t=Clock::now();
                if (!presented) {
                    first=t;
                    std::printf("first_gx t=%.3f vi=%u\n",secs(first-start),guest_retraces());
                } else {
                    const double ms=1000*secs(t-last);
                    all.push_back(ms);
                    window.push_back(ms);
                }
                presented=n;
                last=t;
            }
            if (auto err=glGetError()) { note("GL error",err); return false; }
        } else std::this_thread::sleep_for(500us);
        const auto t=Clock::now();
        if (t-mark>=1s || t>=until) {
            unsigned vi=guest_retraces();
            stats("window",secs(t-start),secs(t-mark),presented-last_gx,vi-last_vi,
                  presented,window,1000*secs(t-last));
            window.clear();
            mark=t;
            last_vi=vi;
            last_gx=presented;
        }
    }
    const auto end=Clock::now();
    stats("summary",secs(end-start),secs(end-start),presented,guest_retraces(),
          presented,all,1000*secs(end-last));
    if (shot.pending) {
        const auto timeout=end+1s;
        while (shot.pending && Clock::now()<timeout) {
            shot.poll(o,dir);
            if (shot.pending) std::this_thread::sleep_for(1ms);
        }
    }
    if (shot.index!=o.snapshots.size())
        std::fprintf(stderr,"Unfinished snapshots: %zu\n",o.snapshots.size()-shot.index);
    if (!presented || end-last>3s) {
        std::fprintf(stderr,"No recent complete GX frame. Inspect guest thread state below.\n");
        debug_dump_threads();
        return false;
    }
    return true;
}

void interrupt() { plat_watchdog(2,124); debug_dump_threads(); plat_exit_now(130); }
void fault(const void *p,int code) {
    plat_watchdog(2,124);
    std::fprintf(stderr,"FAULT address=%p signal=%d\n",p,code);
    plat_backtrace_print();
    debug_dump_threads();
    plat_exit_now(128+code);
}
}

int main(int argc,char **argv) {
    Options options;
    if (!parse(argc,argv,options)) {
        std::fprintf(stderr,"Usage: %s ISO data-directory seconds [height=480] "
                     "[--input script.txt] [--snapshots 3,10,25] [--sample] [--standard]\n",argv[0]);
        return 2;
    }
    if (!setup_valid_disc(argv[1])) { std::fputs("Wrong disc or revision\n",stderr); return 2; }
    if (mkdir(argv[2],0700)!=0 && errno!=EEXIST) { std::perror(argv[2]); return 2; }
    std::setvbuf(stdout,nullptr,_IOLBF,0);
    plat_install_crash_handlers(interrupt,fault);
    plat_watchdog(options.seconds+40,124);
    setenv("EGL_PLATFORM","surfaceless",1);
    setenv("MESA_SHADER_CACHE_DISABLE","true",1);
    if (!gl_display_init(options.height,60,note)) return 1;
    bool ok=run(options,argv[1],argv[2]);
    guest_shutdown();
    gl_display_shutdown();
    std::fflush(nullptr);
    std::_Exit(ok ? 0 : 1);
}
