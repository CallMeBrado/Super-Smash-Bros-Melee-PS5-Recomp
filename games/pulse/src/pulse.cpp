// SPDX-License-Identifier: GPL-3.0-or-later
// Pulse is a self-contained hook example. Its three-instruction guest
// function advances the phase. The native half submits one GX draw per field.
#include "recomp.h"
#include "gx/render.h"
#include <cmath>
#include <cstring>
#include <utility>

extern "C" void __real_fn_80004000(CPU *);
extern std::atomic<uint32_t> g_vi_retrace_count;

namespace {
constexpr float tau=6.28318530718f;
struct Point { float x,y; };
using Color=uint32_t; // 0xRRGGBB

// Coordinates are in 640x480 picture pixels, relative to screen center.
// Use one untextured vertex-color material for the entire scene.
struct Scene {
    std::unique_ptr<gx::Batch> batch=std::make_unique<gx::Batch>();

    Scene() {
        batch->verts.reserve(3200);
        batch->indices.reserve(5400);
    }
    unsigned vertex(Point p,Color rgb) {
        auto &v=batch->verts.emplace_back();
        v.pos[0]=p.x/320; v.pos[1]=p.y/240; v.pos[2]=-1;
        v.col[0][0]=uint8_t(rgb>>16); v.col[0][1]=uint8_t(rgb>>8);
        v.col[0][2]=uint8_t(rgb);     v.col[0][3]=255;
        std::memset(v.col[1],0,4);
        return unsigned(batch->verts.size()-1);
    }
    void triangle(unsigned a,unsigned b,unsigned c) {
        batch->indices.insert(batch->indices.end(),{a,b,c});
    }
    void diamond(Point p,float r,Color light,Color shade) {
        auto a=vertex({p.x,p.y-r},light), b=vertex({p.x+r*.68f,p.y},shade);
        auto c=vertex({p.x,p.y+r},shade), d=vertex({p.x-r*.68f,p.y},light);
        triangle(a,b,c);
        triangle(c,d,a);
    }
    void sky(float t) {
        // A radial gradient and a deterministic field of twinkling stars.
        unsigned center=vertex({0,0},0x403285);
        for (int i=0;i<=48;i++) {
            float a=tau*i/48;
            unsigned edge=vertex({412*std::cos(a),412*std::sin(a)},0x030515);
            if (i) triangle(center,edge-1,edge);
        }
        for (int i=0;i<132;i++) {
            float x=float((i*277)%640)-320, y=float((i*i*13+i*41)%479)-239;
            float r=1.15f+.7f*std::sin(3*t+i);
            if (i%13==0) diamond({x,y},r*2.7f,0xfff6df,0x9b8aff);
            else diamond({x,y},r,0x91bbff,0x294380);
        }
    }
    void crystal(float t,float radius) {
        // Spin a faceted bipyramid. The upper and lower faces have different
        // silhouettes because the camera looks down onto the equator.
        const Point top={0,-1.14f*radius}, bottom={0,1.14f*radius};
        const auto rim=[=](float a) -> Point {
            return {radius*std::cos(a),radius*.29f*std::sin(a)};
        };
        constexpr int faces=8;
        for (int i=0;i<faces;i++) {
            float a=t+tau*i/faces;
            Point l=rim(a), r=rim(a+tau/faces);
            float light=std::cos(a+tau/(2*faces));
            Color high=light<-.42f ? 0x71fffc : light<.33f ? 0x239eff : 0xb07aff;
            Color low=light<-.42f ? 0x2876ff : light<.33f ? 0x8646ff : 0xf459be;
            // Draw only the faces oriented toward the camera.
            if ((l.x-r.x)*(l.y-top.y)+l.x*(r.y-l.y)>0)
                triangle(vertex(top,0xf7ffff),vertex(l,high),vertex(r,low));
            if ((l.x-r.x)*(bottom.y-l.y)-l.x*(r.y-l.y)>0)
                triangle(vertex(bottom,0x260d88),vertex(l,low),vertex(r,high));
        }
    }
    void orbit(float t,int ring,bool front) {
        // Split each orbit at the plane through the crystal so the far
        // half passes behind it and the near half crosses in front.
        const float tilt=(ring-1)*.67f+.16f*std::sin(2*t+ring);
        const float c=std::cos(tilt), s=std::sin(tilt);
        const float radius=ring==1 ? 246 : 195;
        const auto position=[=](float a,float offset) -> Point {
            float x=(radius+offset)*std::cos(a), y=(54+offset)*std::sin(a);
            return {c*x-s*y,s*x+c*y};
        };
        constexpr Color hues[]={0x29fcf9,0xffb757,0xff52ba};
        const Color hue=hues[ring];
        for (int i=0;i<=64;i++) {
            float a=tau*(i+(front?0:64))/128;
            auto k=vertex(position(a,-.95f),front ? hue : 0x665ebd);
            vertex(position(a,.95f),front ? 0xf2efff : hue);
            if (i) {
                triangle(k-2,k-1,k);
                triangle(k,k-1,k+1);
            }
        }
        const float angle=(ring==1 ? -2 : 3)*t+ring*2.14f;
        if ((std::sin(angle)>=0)!=front) return;
        for (int i=10;i>=0;i--) {
            float a=angle+(ring==1 ? 1 : -1)*i*.055f;
            diamond(position(a,0),i ? (11-i)*.58f : 13.f,0xffffff,hue);
        }
    }

    void submit() {
        gx::PixelState st{};
        st.num_colors=1;
        st.proj[0]=st.proj[2]=1; st.proj[5]=-.5f;
        st.viewport[0]=st.viewport[3]=320;
        st.viewport[1]=st.viewport[4]=240;
        st.viewport[2]=st.viewport[5]=16777215.f;
        st.bp[0x21]=(639<<12)|479; // Scissor
        st.bp[0x40]=0x1f; st.bp[0x41]=0x18; // Always pass, write RGBA
        st.bp[0xc0]=0x08fffa; st.bp[0xc1]=0x08ffd0; // TEV pass raster color
        st.bp[0xf3]=0x3f0000;
        st.bp[0xf6]=4; st.bp[0xf7]=14;
        batch->states.push_back(st);

        const auto stride=gx::packed_stride(0);
        batch->packed.resize(batch->verts.size()*stride);
        for (size_t i=0;i<batch->verts.size();i++)
            std::memcpy(batch->packed.data()+i*stride,&batch->verts[i],stride);
        gx::Cmd draw{};
        draw.type=gx::CmdType::Draw;
        draw.count=uint32_t(batch->indices.size());
        draw.vcount=uint32_t(batch->verts.size());
        batch->cmds.push_back(draw);

        gx::Cmd copy{};
        copy.copy.src_w=copy.copy.dst_w=640;
        copy.copy.src_h=copy.copy.dst_h=480;
        copy.copy.dest=0x100000;
        copy.copy.to_xfb=copy.copy.clear=true;
        copy.copy.clear_color=copy.copy.clear_alpha=copy.copy.clear_z=true;
        copy.copy.clear_z_value=0xffffff;
        copy.type=gx::CmdType::Present;
        batch->cmds.push_back(copy);
        copy.type=gx::CmdType::EfbCopy;
        batch->cmds.push_back(copy);
        gx::submit_batch(std::move(batch));
    }
};
}

extern "C" void __wrap_fn_80004000(CPU *c) {
    c->r[3]=0;
    c->r[4]=1;
    for (;;) {
        irq_poll(c);
        const auto field=g_vi_retrace_count.load();
        __real_fn_80004000(c); // r3 = (r3 + r4) & 255, from the demo DOL
        const float t=tau*c->r[3]/256;
        Scene scene;
        scene.sky(t);
        for (int i=0;i<3;i++) scene.orbit(t,i,false);
        scene.crystal(t,94+8*std::sin(2*t));
        for (int i=0;i<3;i++) scene.orbit(t,i,true);
        scene.submit();
        // Advance the same virtual clock used by recompiled titles, including
        // their input, audio and VI events. Do not busy-wait on wall time.
        while (g_vi_retrace_count.load()==field) idle_hint(c);
    }
}
