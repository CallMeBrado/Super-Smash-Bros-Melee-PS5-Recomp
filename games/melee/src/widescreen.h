// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gx/render.h"
#include <cmath>

namespace melee {
inline bool full_view(const gx::PixelState &s)
{
    // The 640x480 game camera shares the EFB with shadow maps and other
    // offscreen passes. The latter keep their original projection and clip.
    const auto *vp=s.viewport;
    return std::abs(vp[0]-320.f)<.5f && std::abs(vp[1]+240.f)<.5f;
}

inline bool stage_camera(const gx::PixelState &s)
{
    // GALE01 uses near/far 0.1/16384 or 1/30000 on VS stages. The lens
    // angle changes during zooms, including the opening close-ups. The
    // HUD, menus and movies use different depth ranges.
    const auto *p=s.proj;
    if (!full_view(s) || p[6]!=0) return false;
    const bool standard=std::abs(p[4]+.1f/(16384.f-.1f))<1.e-7f && std::abs(p[5]+.1f)<.0001f;
    const bool versus=std::abs(p[4]+1.f/29999.f)<1.e-7f && std::abs(p[5]+1.f)<.0001f;
    return standard || versus;
}

inline bool widen(gx::Batch &batch)
{
    bool fight=false;
    for (const auto &s:batch.states)
        if (stage_camera(s)) { fight=true; break; }
    if (!fight) return false;

    // Apply Hor+ before clipping and rasterization. For the same height,
    // 3/4 of the new screen width equals the entire old frame. Keep the
    // HUD in the original central area and preserve asymmetric offsets.
    // No guest camera, game logic, or vertex data is changed.
    for (auto &s:batch.states) {
        if (!full_view(s)) continue;
        s.proj[0]*=.75f;
        s.proj[1]*=.75f;
    }
    return true;
}
}
