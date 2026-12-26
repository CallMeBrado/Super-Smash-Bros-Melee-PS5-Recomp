// SPDX-License-Identifier: GPL-3.0-or-later
#include "pads.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main()
{
    const uint16_t buttons[BIND_COUNT]={PAD_A,PAD_B,PAD_X,PAD_Y,PAD_Z,PAD_L,PAD_R,PAD_START,
                                        PAD_UP,PAD_RIGHT,PAD_DOWN,PAD_LEFT};
    AppPad pad={0,128,128,128,128,0,0,1};
    Tuning t{};
    t.trigger=200;
    t.right_dead=15;
    std::memcpy(t.keys,default_keys,BIND_COUNT);
    for (unsigned i=0;i<BIND_COUNT;++i) {
        pad.buttons=1u<<default_keys[i];
        assert(game_pad(pad).buttons==buttons[i]);
        assert(game_pad(pad,15,100,control_word(&t)).buttons==buttons[i]);
    }

    // Explicitly exercise trigger remapping even on games that bind L
    // and R to digital inputs by default.
    const unsigned char custom[BIND_COUNT]={8,13,15,12,11,14,9,3,4,5,6,7};
    std::memcpy(t.keys,custom,BIND_COUNT);
    auto mapped=[&] {return game_pad(pad,15,100,control_word(&t));};
    pad.buttons=1u<<14;
    assert(mapped().buttons==PAD_L && mapped().trig_l==255);
    pad.buttons=0;
    pad.l2=199;
    pad.r2=60;
    assert(!mapped().buttons && mapped().trig_l==0 && mapped().trig_r==60);
    pad.l2=200;
    assert(mapped().buttons==PAD_A && mapped().trig_l==0);
    pad.r2=201;
    assert(mapped().buttons==(PAD_A|PAD_R));
    pad.lx=255; pad.ly=0; t.swap_sticks=1;
    assert(mapped().stick_x==128 && mapped().stick_y==128);
    assert(mapped().cstick_x==228 && mapped().cstick_y==228);
    pad.connected=0;
    assert(!mapped().connected && !mapped().buttons && !mapped().trig_l && !mapped().trig_r);
    assert(mapped().stick_x==128 && mapped().cstick_x==128);

    for (int dead:{0,15,32}) for (int sensitivity:{50,100,150}) {
        assert(game_axis(0,false,dead,sensitivity)==28);
        assert(game_axis(255,false,dead,sensitivity)==228);
        unsigned previous=0;
        for (int i=0;i<256;++i) {
            auto value=game_axis(i,false,dead,sensitivity);
            assert(value>=previous);
            assert((value==128)==(i>=128-dead && i<=128+dead));
            assert(value+game_axis(i,true,dead,sensitivity)==256);
            previous=value;
        }
    }
    std::puts("Controller defaults, trigger travel, remapping, dead zones and disconnects passed");
}
