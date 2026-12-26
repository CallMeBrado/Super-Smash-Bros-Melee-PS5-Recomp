// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "arena/stages.h"
#include "gx/render.h"
#include "gx/texture.h"
#include <algorithm>

namespace melee {
// The GALE01 r2 MnSlMap.usd CI8 thumbnails in the pinned GX decoder's
// TexData hash space. These keys include all referenced palette entries.
// Check the original dimensions and format too: character buttons use
// the same dimensions but a different palette and different content.
inline int stage_tile_id(const gx::TexData &t)
{
    if (!((t.width==64 && t.height==56) || (t.width==48 && t.height==48))) return 0;
    static constexpr struct { uint64_t hash; int id; } keys[]={
        {0x709827fb4495e1c0ull, 2},
        {0x4c0fb891e20e128aull, 3},
        {0x4a9d99b211edee94ull, 4},
        {0xaddac7c5f40caf1dull, 5},
        {0xaff890bb0e370296ull, 6},
        {0x8e4baf3f75b34adaull, 7},
        {0xee76148104b71c10ull, 8},
        {0x8d1a1c4e8b41359dull, 9},
        {0x021cc2c2c4ae3722ull,10},
        {0xdc4d9345f487105dull,11},
        {0x2eebad165583babdull,12},
        {0x0987667dd1589dfeull,13},
        {0x7663e17690932279ull,14},
        {0x5ed2f5c9fbfb3c52ull,15},
        {0x3ec53118d1b0a362ull,16},
        {0x42f339ff810f9aafull,17},
        {0xa8d3712354c26df7ull,18},
        {0xef357ca39d5d763aull,19},
        {0x12593f6c4a631dd0ull,20},
        {0xaeff87761172024aull,22},
        {0x3ce5d1a4b0f6a166ull,23},
        {0xb8b297accf40b714ull,24},
        {0xedf7981d4c426aacull,25},
        {0xee1aadea331f51f3ull,27},
        {0xdf3174ab67ee81fbull,28},
        {0xeb2ce11d3a185569ull,29},
        {0x7d1c7a9ff9a7e308ull,30},
        {0xa644e7d32e8f5e60ull,31},
        {0x5a5bb163eb22eca4ull,32},
    };
    for (auto key:keys) {
        bool past=key.id>=28 && key.id<=30;
        if (key.hash==t.hash && past==(t.width==48)) return key.id;
    }
    return 0;
}

// Called only once on a new matching texture variant, after Dolphin
// pack matching. The id/hash stay intact so explicit pack overrides still
// win when they are published by gl_hd, and eviction remains unchanged.
inline void stage_tile(gx::TexData &t,const gx::TexParams &p)
{
    if (p.fmt!=gx::TF_CI8 || p.tlut_fmt!=1 || p.levels!=1) return;
    int stage=stage_tile_id(t);
    if (!stage) return;
    int w=0,h=0;
    const uint32_t *pixels=arena_stage_hd(stage,&w,&h);
    if (!pixels || w<=int(t.width) || h<=int(t.height) || w>4096 || h>4096) return;
    // The offline menu uses 8:7 tiles or square Past Stages. Preserve
    // proportions with a centered crop, keeping source pixel density.
    int width=std::min(w,h*int(t.width)/int(t.height));
    int height=std::min(h,w*int(t.height)/int(t.width));
    const int left=(w-width)/2,top=(h-height)/2;
    t.width=width;
    t.height=height;
    t.levels.resize(1);
    auto &out=t.levels[0];
    out.resize(size_t(width)*height);
    for (int y=0;y<height;y++) {
        auto *row=pixels+(top+y)*w+left;
        for (int x=0;x<width;x++) {
            // The UI canvas is BGRA, the GL texture path is RGBA8.
            uint32_t c=row[x];
            out[y*width+x]=(c&0xff00ff00) | ((c>>16)&255) | ((c&255)<<16);
        }
    }
}
}
