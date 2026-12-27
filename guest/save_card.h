// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace save_card {
// Called once before EXI initializes slot A. The path outlives the guest.
const char *select_profile(const char *data, int32_t user);
bool ready();
// The sound output bit belongs to console SRAM, separate from game saves.
bool load_stereo();
bool store_stereo(bool stereo);
}
