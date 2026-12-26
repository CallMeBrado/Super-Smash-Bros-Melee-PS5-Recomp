// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gx/render.h"

namespace gl_render {
struct FrameStats { unsigned draws; };
FrameStats stats();
// The platform owns the current GL context and loads GLAD before this call.
bool configure(int height, bool widescreen, const char *cache_path);
// Display thread. 1 disables anisotropy. The driver limit is rounded
// down to a supported menu choice, up to 16x.
int anisotropy_limit();
void set_anisotropy(int factor);
// Execute the complete command stream, including guest writebacks. True
// only when GX has assembled a complete display frame.
bool submit(gx::Batch &batch);
// GL_RGBA8, row zero at the bottom. Valid until the next display frame.
unsigned texture();
float visible_fraction();
void shutdown();
}
