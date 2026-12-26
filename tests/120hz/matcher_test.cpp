// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone host test with synthetic GX draws, no game or GPU required.
#include "pairs.h"
#include "visibility.h"
#include "gx/render.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <limits>

using namespace gx;
gx::Batch::~Batch()=default;
static const unsigned stride=packed_stride(1);

static void mesh(Batch &b,unsigned tex,float x,unsigned count=3) {
    Cmd c{};
    c.type=CmdType::Draw;
    c.state=b.states.size();
    c.vfirst=b.verts.size();
    c.first=b.indices.size();
    c.vcount=c.count=count;
    PixelState s{};
    s.num_texgens=1;
    s.tex_id[0]=tex;
    s.proj[0]=s.proj[2]=1;
    s.proj[4]=-.1f/(16384.f-.1f);
    s.proj[5]=-.1f;
    s.viewport[0]=320;
    s.viewport[1]=-240;
    b.cmds.push_back(c);
    b.states.push_back(s);
    b.verts.resize(c.vfirst+count);
    b.packed.resize(b.verts.size()*stride);
    for (unsigned i=0;i<count;++i) {
        auto &v=b.verts[c.vfirst+i];
        v.pos[0]=x+(i%3==1);
        v.pos[1]=float(i%3==2);
        v.pos[2]=-500;
        v.src_idx=i;
        v.src_draw=c.state;
        memset(v.col,int(c.state),sizeof v.col);
        memset(v.tex,0,sizeof v.tex);
        v.tex[0][0]=float(c.state);
        b.indices.push_back(c.vfirst+i);
        memcpy(b.packed.data()+(c.vfirst+i)*stride,&v,stride);
    }
}

static void reverse_packing(Batch &b) {
    std::swap_ranges(b.packed.begin(),b.packed.begin()+3*stride,b.packed.begin()+3*stride);
    b.cmds[0].base_vertex=3;
    b.cmds[1].base_vertex=-3;
}

static void reordered() {
    Batch prev,curr,expected;
    mesh(prev,1,100); mesh(prev,1,-100); mesh(prev,2,10);
    mesh(curr,1,-98); mesh(curr,3,0); mesh(curr,1,104); mesh(curr,2,14);
    mesh(expected,1,-99); mesh(expected,3,0); mesh(expected,1,102); mesh(expected,2,12);
    reverse_packing(curr);
    reverse_packing(expected);
    const auto a=prev.packed,b=curr.packed;
    interp::Midpoint m;
    assert(interp::prepare(prev,curr,m));
    assert(m.total==12 && m.matched==9 && m.moved==9);
    assert(m.packed==expected.packed); // includes current colours, UVs and new mesh
    assert(prev.packed==a && curr.packed==b);
    assert(prev.verts[0].pos[0]==100 && curr.verts[0].pos[0]==-98);
    assert(!interp::prepare(curr,curr,m)); // no movement, no stale midpoint
    assert(!m.moved && m.packed.empty());
}

static void exclusions() {
    Batch prev,curr,expected;
    for (auto *b:{&prev,&curr,&expected}) {
        mesh(*b,1,b==&prev ? 0 : b==&curr ? 4 : 2);
        for (unsigned i=1;i<6;++i) mesh(*b,i+1,b==&prev ? 0 : 4);
        b->states[1].proj[6]=1; // orthographic
        b->states[2].view_space=1;
        b->states[3].bp[0]=0x80000;
        b->verts[b->cmds[4].vfirst].src_idx=UINT32_MAX;
        b->cmds[5].prim=1;
    }
    interp::Midpoint m;
    assert(interp::prepare(prev,curr,m));
    assert(m.total==3 && m.moved==3 && m.packed==expected.packed);
}

static void cuts_and_bad_data() {
    Batch prev,curr;
    mesh(prev,1,0);
    mesh(curr,1,2);
    interp::Midpoint m;
    auto reject=[&] { assert(!interp::prepare(prev,curr,m) && m.packed.empty()); };
    prev.states[0].proj[0]=1.03125f;
    assert(interp::prepare(prev,curr,m));
    float x;
    memcpy(&x,m.packed.data()+stride,sizeof x);
    assert(x==2.015625f); // halfway through a small zoom
    prev.states[0].proj[0]=2; reject();
    prev.states[0].proj[0]=1;
    curr.states[0].viewport[3]=304; reject();
    curr.states[0].viewport[3]=0;
    curr.indices[1]=2; reject();
    curr.indices[1]=1;
    curr.verts[1].src_idx=3; reject();
    curr.verts[1].src_idx=1;
    curr.verts[1].pos[0]=std::numeric_limits<float>::infinity(); reject();
    curr.verts[1].pos[0]=std::numeric_limits<float>::quiet_NaN(); reject();
    curr.verts[1].pos[0]=10000; reject();
    curr.verts[1].pos[0]=3;
    curr.cmds[0].base_vertex=-1; reject();
    curr.cmds[0].base_vertex=1; reject();
    curr.cmds[0].base_vertex=0;
    curr.cmds[0].vfirst=UINT32_MAX; reject();
    curr.cmds[0].vfirst=0;
    curr.cmds[0].state=1; reject();
    curr.cmds[0].state=0;
    assert(interp::prepare(prev,curr,m));
    mesh(prev,2,0); mesh(curr,2,5000);
    reject(); // one overlapping object across a cut
    mesh(prev,3,0); mesh(curr,3,2);
    prev.verts[4].pos[0]=std::numeric_limits<float>::quiet_NaN();
    assert(interp::prepare(prev,curr,m) && m.matched==6);
    assert(!memcmp(m.packed.data()+3*stride,curr.packed.data()+3*stride,3*stride));
}

static void instances() {
    Batch prev,curr,expected;
    for (auto *b:{&prev,&curr,&expected}) {
        float x=b==&prev ? 0 : b==&curr ? 9 : 4.5f;
        b->mtxs={1,0,0,x, 0,1,0,0, 0,0,1,0};
        mesh(*b,1,x,1026);
        // The camera moves farther than the gap between two copies.
        mesh(*b,2,x);
        mesh(*b,2,x+8);
    }
    interp::Midpoint m;
    assert(interp::prepare(prev,curr,m) && m.packed==expected.packed);
    Batch a,b;
    mesh(a,1,0); mesh(a,1,8);
    mesh(b,1,4); mesh(b,1,4);
    assert(!interp::prepare(a,b,m)); // equally plausible previous instances
}

static void half_turn() {
    Batch prev,curr,expected;
    mesh(prev,1,0);
    mesh(curr,1,4);
    mesh(expected,1,2);
    prev.mtxs={-1,0,0,0, 0,-1,0,0, 0,0,1,-500};
    curr.mtxs={ 1,0,0,4, 0, 1,0,0, 0,0,1,-500};
    prev.verts[1].pos[0]=prev.verts[2].pos[1]=-1;
    for (unsigned i=1;i<3;++i) memcpy(prev.packed.data()+i*stride,prev.verts[i].pos,12);
    interp::Midpoint m;
    // All three vertices collapse to (2,0,-500) under a naive average.
    assert(interp::prepare(prev,curr,m) && m.packed==expected.packed);
}

static void eligibility() {
    Batch b;
    mesh(b,1,0);
    Cmd c{};
    c.copy.src_w=640;
    c.copy.src_h=480;
    c.copy.clear=c.copy.to_xfb=c.copy.clear_color=c.copy.clear_alpha=c.copy.clear_z=true;
    c.type=CmdType::Present;
    b.cmds.push_back(c);
    c.type=CmdType::EfbCopy;
    b.cmds.push_back(c);
    assert(interp::safe(b));
    b.cmds.back().copy.writeback=true;
    assert(!interp::safe(b));
    b.cmds.back().copy.writeback=false;
    b.cmds.back().copy.clear_z=false;
    assert(!interp::safe(b));
    b.cmds.back().copy.clear_z=true;
    b.states.front().viewport[0]=128;
    assert(!interp::safe(b));
    b.states.front().viewport[0]=320;
    b.states.front().proj[5]=-1;
    assert(!interp::safe(b));
}

static void reuse_only_complete_passes() {
    Batch b;
    mesh(b,1,0);
    auto &s=b.states[0];
    s.viewport[0]=40; s.viewport[1]=-30;
    s.viewport[3]=40; s.viewport[4]=30;
    s.bp[0x21]=(79<<12)|59;
    Cmd copy{};
    copy.type=CmdType::EfbCopy;
    copy.copy.src_w=copy.copy.dst_w=80;
    copy.copy.src_h=copy.copy.dst_h=60;
    copy.copy.clear=copy.copy.clear_color=copy.copy.clear_z=true;
    copy.copy.format=4;
    copy.copy.tex_id=17;
    b.cmds.push_back(copy);
    mesh(b,2,1);
    Cmd xfb{};
    xfb.type=CmdType::Present;
    xfb.copy.src_w=640;
    xfb.copy.src_h=480;
    xfb.copy.to_xfb=xfb.copy.clear=xfb.copy.clear_color=xfb.copy.clear_z=xfb.copy.clear_alpha=true;
    b.cmds.push_back(xfb);
    xfb.type=CmdType::EfbCopy;
    b.cmds.push_back(xfb);
    assert(interp::safe(b) && interp::reusable_prefix(b)==2);
    b.cmds[1].copy.writeback=true;
    assert(!interp::safe(b) && !interp::reusable_prefix(b));
    b.cmds[1].copy.writeback=false;
    b.cmds[1].copy.clear=false;
    assert(!interp::reusable_prefix(b));
    b.cmds[1].copy.clear=true;
    b.states[0].bp[0x21]=(100<<12)|59;
    assert(!interp::reusable_prefix(b));
}

static void cull_only_fully_outside() {
    Batch b;
    mesh(b,1,550);
    auto &s=b.states.front();
    s.viewport[3]=320;
    s.viewport[4]=240;
    assert(melee::clipped(b,b.cmds[0]));
    // The midpoint moved one vertex back inside the frustum.
    const float inside=200;
    memcpy(b.packed.data(),&inside,sizeof inside);
    assert(!melee::clipped(b,b.cmds[0]));
    s.proj[1]=1;
    assert(!melee::clipped(b,b.cmds[0]));
}

static void compact_shadow() {
    Batch b;
    mesh(b,1,0);
    auto &s=b.states[0];
    s.proj[6]=1;
    s.viewport[0]=128; s.viewport[1]=-128;
    s.viewport[3]=128; s.viewport[4]=128;
    s.bp[0x20]=(2<<12)|2;
    s.bp[0x21]=(253<<12)|253;
    Cmd copy{};
    copy.type=CmdType::EfbCopy;
    copy.copy.src_w=copy.copy.dst_w=copy.copy.src_h=copy.copy.dst_h=256;
    copy.copy.clear=copy.copy.clear_color=true;
    copy.copy.tex_id=1;
    b.cmds.push_back(copy);
    mesh(b,2,1);
    b.cmds.emplace_back().type=CmdType::Present;
    b.cmds.emplace_back().type=CmdType::EfbCopy;
    auto end=interp::reusable_prefix(b);
    assert(end==2);
    b.cmds[2].state=0; // shared state is never compacted
    interp::compact_masks(b,end);
    assert(b.states[0].viewport[0]==128);
    b.cmds[2].state=1;
    interp::compact_masks(b,end);
    assert(b.states[0].viewport[0]==64 && b.states[0].viewport[1]==-64);
    assert(b.states[0].bp[0x20]==((1<<12)|1) && b.states[0].bp[0x21]==((126<<12)|126));
    assert(b.cmds[1].copy.src_w==128 && b.cmds[1].copy.dst_h==128);
    assert(b.states[1].viewport[0]==320);
}

// Use the production handoff with a small, ordered mock GX stream.
static std::atomic<unsigned> sequence;
std::unique_ptr<Batch> gx::take_batch(int) {
    auto b=std::make_unique<Batch>();
    unsigned n=++sequence;
    mesh(*b,1,n);
    Cmd c{};
    c.copy.src_w=640; c.copy.src_h=480;
    c.copy.clear=c.copy.to_xfb=c.copy.clear_color=c.copy.clear_alpha=c.copy.clear_z=true;
    c.type=CmdType::Present;
    b->cmds.push_back(c);
    c.type=CmdType::EfbCopy;
    b->cmds.push_back(c);
    return b;
}

static void ordered_feed() {
    interp::Feed feed;
    feed.configure(2160,true,true);
    bool mid=false;
    for (unsigned n=1;n<=32;n++) {
        assert(feed.take(1000,true));
        assert(feed.current.batch->verts[0].pos[0]==n);
        if (feed.current.matched) {
            float x;
            memcpy(&x,feed.current.mid.packed.data(),sizeof(x));
            assert(x==n-.5f);
            assert(feed.current.batch->states[0].proj[0]==.75f);
            mid=true;
        }
    }
    assert(mid);
    feed.configure(2160,false,false);
    for (int i=0;i<3;i++) assert(feed.take(1000,false));
    assert(!feed.current.eligible && !feed.current.expanded);
    feed.stop();
}

int main() {
    ordered_feed();
    compact_shadow();
    cull_only_fully_outside();
    reuse_only_complete_passes();
    reordered();
    exclusions();
    cuts_and_bad_data();
    instances();
    half_turn();
    eligibility();
}
