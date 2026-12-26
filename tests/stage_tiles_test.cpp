// SPDX-License-Identifier: GPL-3.0-or-later
#include "stage_tiles.h"
#include <cassert>
#include <cstdio>

static uint32_t preview[160*90];
static int requested;
static bool missing;
extern "C" const uint32_t *arena_stage_hd(int stage,int *w,int *h)
{
    requested=stage;
    if (missing) return nullptr;
    *w=160;
    *h=90;
    return preview;
}

#ifdef MELEE_STAGE_HD
// The standalone decoder test uses a synthetic page of RAM and reads
// the original CI8 pages and their TLUTs from the locally supplied ISO.
#include "texnames.h"
static uint8_t ram[8192];
uint8_t *g_mem=ram;
namespace hd {
bool enabled() { return true; }
bool texture_name(char (&)[64],const gx::TexParams &,const uint8_t *,uint32_t,
                  const uint8_t *,uint32_t) { return true; }
static uint32_t id;
static uint64_t hash;
void replace(gx::TexData &t,const char *) {
    id=t.id;
    hash=t.hash;
    assert(t.width==64 || t.width==48);
}
}

static void all_tiles(const char *path)
{
    FILE *iso=std::fopen(path,"rb");
    assert(iso);
    constexpr int ids[]={4,11,5,12,13,14,6,15,8,16,2,17,7,22,3,23,10,24,9,18,19,20,25,27,31,32,28,29,30};
    for (int i=0;i<29;i++) {
        unsigned offset=i<26 ? 0xe2a0+0x1020*i : 0x285e0+0xb20*(i-26);
        unsigned w=i<26 ? 64:48,h=i<26 ? 56:48;
        assert(!std::fseek(iso,0x165df3a0+32+offset,SEEK_SET));
        assert(std::fread(ram,1,w*h+512,iso)==w*h+512);
        ++gx::g_frame_counter;
        gx::tlut_load(w*h,0,512);
        gx::TexParams params{0,gx::TF_CI8,w,h,1,0,1};
        std::vector<std::shared_ptr<gx::TexData>> fresh;
        requested=0;
        auto lookup=gx::texture_lookup(params,fresh);
        assert(requested==ids[i] && fresh.size()==1 && lookup.id==hd::id);
        assert(fresh[0]->hash==hd::hash && fresh[0]->width==(i<26?102u:90u));
        requested=0;
        assert(gx::texture_lookup(params,fresh).id==lookup.id && fresh.size()==1 && !requested);
    }
    std::fclose(iso);
    std::puts("All 29 installed-disc tiles matched, retaining GX cache and pack keys");
}
#endif

int main(int argc,char **argv)
{
    gx::TexData tex{7,64,56,{{123}},0x709827fb4495e1c0ull};
    gx::TexParams p{0,gx::TF_CI8,64,56,1,0,1};
    missing=true;
    melee::stage_tile(tex,p);
    assert(requested==2 && tex.width==64 && tex.levels[0][0]==123);
    missing=false;
    requested=0;
    p.tlut_fmt=2;
    melee::stage_tile(tex,p);
    p.tlut_fmt=1;
    ++tex.hash;
    melee::stage_tile(tex,p);
    assert(!requested && tex.width==64);
    --tex.hash;
    preview[29]=0xff8833aa;
    melee::stage_tile(tex,p);
    assert(requested==2 && tex.id==7 && tex.width==102 && tex.height==90);
    assert(tex.levels[0].size()==102*90 && tex.levels[0][0]==0xffaa3388);
    std::puts("Offline stage thumbnail fallback, centered crop and RGBA passed");
#ifdef MELEE_STAGE_HD
    assert(argc==2);
    all_tiles(argv[1]);
#else
    (void)argc;
    (void)argv;
#endif
}
