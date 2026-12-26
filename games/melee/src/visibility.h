// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gx/render.h"
#include <cmath>
#include <cstring>

namespace melee {
// Reject an entire indexed triangle run only when every vertex is beyond
// the same plane. Read the packed stream that is being drawn, including
// interpolated positions. Widescreen has already adjusted the projection.
inline bool clipped(const gx::Batch &b,const gx::Cmd &run,const uint8_t *stream=nullptr) {
    if (run.prim || !run.count || run.count%3 || run.state>=b.states.size() ||
        size_t(run.first)+run.count>b.indices.size()) return false;
    const auto &s=b.states[run.state];
    const auto *p=s.proj, *v=s.viewport;
    auto off=s.bp[0x59];
    if (p[6] || p[1] || p[3] || (s.bp[0]&0x80000) ||
        v[0]!=320 || v[1]!=-240 || v[3]-2*(off&1023)!=320 ||
        v[4]-2*((off>>10)&1023)!=240) return false;
    const size_t stride=gx::packed_stride(gx::draw_ntex(s));
    const size_t limit=b.packed.size()/stride;
    if (!stream) stream=b.packed.data();
    unsigned common=31;
    for (unsigned i=0;i<run.count;++i) {
        auto index=b.indices[size_t(run.first)+i];
        size_t vertex=size_t(int64_t(index)+run.base_vertex);
        if (vertex>=limit || index>=b.verts.size()) return false;
        float pos[3];
        std::memcpy(pos,stream+vertex*stride,sizeof(pos));
        float x=p[0]*pos[0], y=p[2]*pos[1], w=-pos[2];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w)) return false;
        float margin=1.001f*std::abs(w)+.001f;
        common&=unsigned(x>margin) | ((x<-margin)<<1) | ((y>margin)<<2) |
                ((y<-margin)<<3) | ((w<-.001f)<<4);
        if (!common) return false;
    }
    return true;
}
}
