// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "interpolate.h"
#include "gx/render.h"
#include "widescreen.h"
#include <chrono>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <pthread.h>

namespace interp {
// Only replay a complete, clearing XFB with no CPU-visible copies. Reuse
// the original packed vertices on the endpoint, and never run a game tick
// for the extra image.
inline bool safe(const gx::Batch &b) {
    const size_t n=b.cmds.size();
    if (n<3 || b.cmds[n-2].type!=gx::CmdType::Present ||
        b.cmds.back().type!=gx::CmdType::EfbCopy) return false;
    for (size_t i=0;i<n;++i) {
        const auto &cmd=b.cmds[i];
        if (cmd.type==gx::CmdType::Draw) continue;
        const auto &c=cmd.copy;
        if (c.writeback) return false;
        if (i<n-2) {
            if (cmd.type!=gx::CmdType::EfbCopy || c.to_xfb) return false;
        } else if (!c.to_xfb || !c.clear || !c.clear_color || !c.clear_alpha ||
                   !c.clear_z || c.src_x || c.src_y || c.src_w!=640 || c.src_h!=480) {
            return false;
        }
    }
    for (auto &s:b.states) if (melee::stage_camera(s)) return true;
    return false;
}

// Only the full-size stage camera gets replacement vertices. The small
// reflection and shadow passes at the start of a fight are identical in
// both halves of the pair. A cleared, GPU-only pass can keep its textures
// for the second half. Never skip a partial pass or a display copy.
inline size_t reusable_prefix(const gx::Batch &b) {
    if (b.cmds.size()<3) return 0;
    const auto &reset=b.cmds.back().copy;
    size_t end=0;
    unsigned w=0,h=0;
    for (size_t i=0;i+2<b.cmds.size();i++) {
        const auto &cmd=b.cmds[i];
        if (cmd.type==gx::CmdType::Draw) {
            const auto &s=b.states[cmd.state];
            const auto *v=s.viewport;
            const bool reflection=v[0]==40 && v[1]==-30 && !s.proj[6];
            const bool shadow=v[0]==128 && v[1]==-128 && s.proj[6];
            if ((!reflection && !shadow) || s.bp[0]&0x80000) break;
            const unsigned width=reflection ? 80 : 256, height=reflection ? 60 : 256;
            if (w && (w!=width || h!=height)) break;
            w=width; h=height;
            const int x=2*(s.bp[0x59]&1023), y=2*((s.bp[0x59]>>10)&1023);
            if (v[3]!=x+v[0] || v[4]!=y-v[1] ||
                int(s.bp[0x21]>>12&2047)-x>=int(w) ||
                int(s.bp[0x21]&2047)-y>=int(h)) break;
            if (shadow && (s.bp[0x40]&16)) break;
            continue;
        }
        const auto &c=cmd.copy;
        if (cmd.type!=gx::CmdType::EfbCopy || !w || !c.tex_id || c.writeback || c.to_xfb ||
            c.src_x || c.src_y || c.src_w!=w || c.src_h!=h || c.dst_w!=w || c.dst_h!=h ||
            !c.clear || !c.clear_color || c.clear_rgba!=reset.clear_rgba ||
            (c.clear_z && c.clear_z_value!=reset.clear_z_value) ||
            (w==80 && (!c.clear_z || c.format!=4)) || (w==256 && c.format!=0)) break;
        w=h=0;
        end=i+1;
    }
    return end;
}

// At 4K a 256-square shadow can otherwise cost a 1536-square copy.
// Keep the guest projection, receiver UVs and shadow coverage, but raster
// and store these R4 masks at half the supersampling factor. Only modify
// states owned exclusively by the validated offscreen prefix.
inline void compact_masks(gx::Batch &b,size_t end) {
    if (!end) return;
    size_t last=0;
    for (size_t i=0;i<end;i++) {
        const auto &cmd=b.cmds[i];
        if (cmd.type==gx::CmdType::Draw) last=std::max(last,size_t(cmd.state));
    }
    if (last>=b.states.size()) return;
    for (size_t i=end;i<b.cmds.size();++i)
        if (b.cmds[i].type==gx::CmdType::Draw && b.cmds[i].state<=last) return;
    for (size_t i=0;i<=last;++i) {
        auto &s=b.states[i];
        auto *v=s.viewport;
        if (v[0]!=128 || v[1]!=-128 || !s.proj[6]) continue;
        const int x=2*(s.bp[0x59]&1023), y=2*((s.bp[0x59]>>10)&1023);
        v[0]=64; v[1]=-64; v[3]=x+64; v[4]=y+64;
        for (int reg:{0x20,0x21}) {
            auto a=s.bp[reg];
            int left=int((a>>12)&2047)-x, top=int(a&2047)-y;
            s.bp[reg]=(a&~0x7ff7ffu) | (uint32_t(x+left/2)<<12) | uint32_t(y+top/2);
        }
    }
    for (size_t i=0;i<end;++i) {
        auto &cmd=b.cmds[i];
        if (cmd.type!=gx::CmdType::EfbCopy || cmd.copy.src_w!=256) continue;
        auto &c=cmd.copy;
        c.src_w=c.dst_w=c.src_h=c.dst_h=128;
    }
}

using Clock=std::chrono::steady_clock;
struct Prepared {
    std::shared_ptr<gx::Batch> batch;
    Midpoint mid;
    Clock::time_point arrival{};
    size_t prefix=0;
    bool expanded=false, matched=false, eligible=false;
};

// The worker is the only consumer of the GX queue after start. Publish a
// single pending batch, never coalesce or reorder writes. Holding the
// previous batch lets the worker read its immutable geometry while GL
// draws. The replacement stream has separate storage.
class Feed {
    std::mutex mutex;
    std::condition_variable ready, consumed;
    std::atomic<unsigned> options{0};
    std::atomic<bool> closing{false};
    pthread_t thread{};
    Prepared pending;
    bool running=false,tried=false;
    int height=0;

    static void *run(void *arg) {
        static_cast<Feed*>(arg)->receive();
        return nullptr;
    }

    void receive() {
        Prepared next;
        std::shared_ptr<gx::Batch> previous;
        Clock::time_point last{};
        bool prior_wide=false;
        while (!closing.load()) {
            {
                std::unique_lock lock(mutex);
                consumed.wait(lock,[&]{return !pending.batch || closing.load();});
                if (closing.load()) return;
            }
            next.batch=gx::take_batch(4);
            if (!next.batch) continue;
            next.arrival=Clock::now();
            unsigned mode=options.load();
            next.expanded=(mode&1) && melee::widen(*next.batch);
            next.eligible=(mode&2) && safe(*next.batch);
            next.prefix=next.eligible ? reusable_prefix(*next.batch) : 0;
            if (height==2160) compact_masks(*next.batch,next.prefix);
            next.matched=next.eligible && previous && prior_wide==next.expanded &&
                         next.arrival-last<std::chrono::milliseconds(30) &&
                         prepare(*previous,*next.batch,next.mid);
            previous=next.eligible ? next.batch : nullptr;
            last=next.arrival;
            prior_wide=next.expanded;
            {
                std::lock_guard lock(mutex);
                std::swap(next,pending);
            }
            ready.notify_one();
        }
    }

public:
    Prepared current;
    std::shared_ptr<gx::Batch> endpoint;
    unsigned added=0,eligible=0;
    size_t prefix=0;
    Clock::time_point deadline{};

    void configure(int h,bool wide,bool smooth) {
        options.store((wide ? 1u : 0u)|(smooth ? 2u : 0u));
        if (!tried && smooth) {
            tried=true;
            height=h;
            running=pthread_create(&thread,nullptr,run,this)==0;
        }
    }

    bool take(int wait_ms,bool wide) {
        current.batch.reset();
        if (!running) {
            current.batch=gx::take_batch(wait_ms);
            if (!current.batch) return false;
            current.expanded=wide && melee::widen(*current.batch);
            current.eligible=current.matched=false;
            return true;
        }
        std::unique_lock lock(mutex);
        if (!pending.batch && (!wait_ms ||
            !ready.wait_for(lock,std::chrono::milliseconds(wait_ms),[&]{return bool(pending.batch);})))
            return false;
        std::swap(current,pending);
        lock.unlock();
        consumed.notify_one();
        return true;
    }

    bool on_time() {
        if (!current.eligible) { deadline={}; return false; }
        ++eligible;
        const auto now=Clock::now();
        // Two refreshes per original frame. An overdue endpoint gets
        // priority over generating a picture from an already stale pair.
        deadline+=std::chrono::microseconds(16683);
        if (now>deadline+std::chrono::microseconds(7200) ||
            now-current.arrival>std::chrono::milliseconds(14)) {
            deadline=now;
            return false;
        }
        if (deadline>now+std::chrono::milliseconds(5)) deadline=now;
        return current.matched;
    }

    void stop() {
        if (running) {
            {
                std::lock_guard lock(mutex);
                closing.store(true);
            }
            consumed.notify_one();
            pthread_join(thread,nullptr);
            running=false;
        }
        pending.batch.reset();
        current.batch.reset();
        endpoint.reset();
    }
};

extern bool replay;
extern size_t replay_start;
extern const uint8_t *positions;
}
