// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "interpolate.h"
#include "gx/render.h"
#include "widescreen.h"
#include <chrono>
#include <memory>

extern "C" int melee_test_enabled(void);

namespace interp {
// Only replay a complete, clearing XFB with no CPU-visible copies. Reuse
// the original packed vertices on the endpoint, and never run a game tick
// for the extra image. All state belongs to the GL display thread.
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

using Clock=std::chrono::steady_clock;
struct Pairs {
    std::unique_ptr<gx::Batch> previous,endpoint;
    Midpoint mid;
    Clock::time_point last{},deadline{};
    unsigned added=0,eligible=0;
    bool aspect=false;

    bool plan(const gx::Batch &batch,bool wide) {
        auto now=Clock::now();
        const bool continuous=previous && aspect==wide && now-last<std::chrono::milliseconds(30);
        last=now;
        aspect=wide;
        ++eligible;
        if (!continuous) {
            deadline=now;
            return false;
        }
        // Sacrifice a midpoint before allowing the display queue to
        // back-pressure the original 59.94 Hz simulation.
        deadline+=std::chrono::microseconds(16683);
        if (now>deadline+std::chrono::milliseconds(5)) {
            deadline=now;
            return false;
        }
        if (deadline>now+std::chrono::milliseconds(4)) deadline=now;
        return prepare(*previous,batch,mid);
    }
};
extern bool replay;
}
