// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "app.h"
#include "tuning.h"
#include "hw/pad.h"
#include <algorithm>

// Map normalized DualSense travel to a GameCube axis. A single curve
// preserves the center, both end stops and the same response on X and Y.
inline uint8_t game_axis(uint8_t raw, bool invert, int dead, int response)
{
    int delta=int(raw)-128;
    int distance=delta<0 ? -delta : delta;
    dead=std::clamp(dead,0,32);
    if (distance<=dead) return 128;
    int span=(delta<0 ? 128 : 127)-dead;
    int travel=distance-dead;
    int scaled=travel*(100*span+(std::clamp(response,50,150)-100)*(span-travel));
    int offset=std::clamp((scaled+span*span/2)/(span*span),1,100);
    return static_cast<uint8_t>(128+((delta<0)!=invert ? -offset : offset));
}

inline PadState game_pad(AppPad p, int dead_zone=15, int sensitivity=100, uint64_t binding=0)
{
    PadState out{};
    if (!p.connected) return out;
    out.connected=true;
    if (binding&(1ULL<<62)) {
        std::swap(p.lx,p.rx);
        std::swap(p.ly,p.ry);
    }
    int right_dead=binding ? (binding>>48)&63 : 15;
    int threshold=binding ? (binding>>54)&255 : 234;
    out.stick_x=game_axis(p.lx,false,dead_zone,sensitivity);
    out.stick_y=game_axis(p.ly,true,dead_zone,sensitivity);
    out.cstick_x=game_axis(p.rx,false,right_dead,100);
    out.cstick_y=game_axis(p.ry,true,right_dead,100);

    // Preserve analog travel on either trigger. A digital binding (or a
    // short tap held by the poller after release) supplies a full press.
    auto pressure=[&](unsigned key)->uint8_t {
        if (key==8 && p.l2) return p.l2;
        if (key==9 && p.r2) return p.r2;
        return p.buttons&(1u<<key) ? 255 : 0;
    };
    constexpr uint16_t actions[BIND_COUNT]={
        PAD_A,PAD_B,PAD_X,PAD_Y,PAD_Z,PAD_L,PAD_R,PAD_START,
        PAD_UP,PAD_RIGHT,PAD_DOWN,PAD_LEFT
    };
    for (int action=0; action<BIND_COUNT; ++action) {
        const auto value=pressure(bound_key(binding,action));
        if (actions[action]==PAD_L) out.trig_l=value;
        if (actions[action]==PAD_R) out.trig_r=value;
        if (value && value>=threshold) out.buttons|=actions[action];
    }
    return out;
}
