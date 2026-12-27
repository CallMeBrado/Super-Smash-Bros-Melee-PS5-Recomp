// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the actual Melee EXI device, per-profile storage and final mixer.
#include "runtime.h"
#include "save_card.h"
#include "sound.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs=std::filesystem;
using Sram=std::array<uint8_t,64>;

static uint32_t transfer(uint32_t data,bool write,unsigned bytes=4) {
    exi_write32(0x10,data);
    exi_write32(0x0c,1u | (write?4u:0u) | ((bytes-1u)<<4));
    return exi_read32(0x10);
}

static void check_audio(bool stereo) {
    int16_t block[AudioGain::frames*2];
    for (unsigned i=0;i<AudioGain::frames;i++) {
        block[i*2]=-32768;
        block[i*2+1]=30000;
    }
    block[2]=block[3]=32767;
    AudioGain{}.apply(block);
    assert(block[0]==(stereo?-32768:-1384) && block[1]==(stereo?30000:-1384));
    assert(block[2]==32767 && block[3]==32767);
}

static Sram boot(const char *dir,int player,bool stereo) {
    g_memcard_path=save_card::select_profile(dir,player);
    assert(g_memcard_path);
    exi_init();
    assert(save_card::ready());
    exi_write32(0,0x100);
    transfer(0x20000100,true);
    Sram s{};
    for (int i=0;i<64;i+=4) {
        auto word=transfer(0,false);
        for (int j=0;j<4;j++) s[i+j]=uint8_t(word>>(24-j*8));
    }
    exi_write32(0,0);
    assert(s[0x13]==(stereo?0x2c:0x28));
    uint16_t sum=0,inv=0;
    for (int i=12;i<20;i+=2) {
        uint16_t w=(s[i]<<8)|s[i+1];
        sum+=w;
        inv+=uint16_t(~w);
    }
    assert(sum==((s[0]<<8)|s[1]) && inv==((s[2]<<8)|s[3]));
    check_audio(stereo);
    return s;
}

static void set_mode(bool stereo) {
    exi_write32(0,0x100);
    transfer(0xa0000100u+(0x13u<<6),true);
    transfer(stereo?0x2c000000u:0x28000000u,true,1);
    exi_write32(0,0);
    check_audio(stereo);
}

int main() {
    char root[]="build/check/sound-XXXXXX";
    assert(mkdtemp(root));
    const fs::path path=fs::path(root)/"profiles/00000001/sound-mode.bin";
    auto s=boot(root,1,true);
    assert(!fs::exists(path));
    // A full SRAM write, as used by OSSetSoundMode. Change only the stereo
    // bit and its two checksums. Do not change any memory-card data.
    s[0x13]&=~4u;
    s[1]-=4;
    s[3]+=4;
    exi_write32(0,0x100);
    transfer(0xa0000100,true);
    for (int i=0;i<64;i+=4)
        transfer(uint32_t(s[i])<<24 | uint32_t(s[i+1])<<16 | uint32_t(s[i+2])<<8 | s[i+3],true);
    exi_write32(0,0);
    check_audio(false);
    assert(fs::file_size(path)==1);
    boot(root,2,true);
    assert(boot(root,1,false)==s);
    set_mode(true);
    boot(root,1,true);
    set_mode(false);
    boot(root,1,false);
    // Interrupted writes and damaged preferences must not block boot.
    assert(fs::create_directory(path.string()+".tmp"));
    set_mode(true);
    boot(root,1,false);
    fs::remove(path.string()+".tmp");
    std::ofstream(path,std::ios::binary).put(2);
    boot(root,1,true);
    std::ofstream(path,std::ios::binary).write("\0\0",2);
    boot(root,1,true);
    std::ofstream(path,std::ios::binary).close();
    boot(root,1,true);
    assert(!save_card::select_profile(root,-1));
    assert(!save_card::store_stereo(false));
    fs::remove_all(root);
    std::puts("Melee Mono/Stereo reload, output, profile isolation and recovery passed");
}
