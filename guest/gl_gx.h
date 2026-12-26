// SPDX-License-Identifier: GPL-3.0-or-later
// Hooks used by the build's private copy of the pinned GL backend.
#pragma once
#include "gx/render.h"
#include "gl_render.h"

namespace gx {
void prime_programs();
}

namespace gl_render {
extern FrameStats work;
// Hand a completed full-screen colour attachment to the compositor.
// No readback or additional full-resolution copy is needed.
bool take_frame(unsigned fbo, unsigned &texture, unsigned width, unsigned height);
// Both the EXT and ARB versions use these same OpenGL constants. The
// pinned GLAD headers only define symbols in core OpenGL 3.3.
constexpr unsigned texture_anisotropy=0x84fe, max_texture_anisotropy=0x84ff;
extern int anisotropy;
void error(const char *message, ...);
}
