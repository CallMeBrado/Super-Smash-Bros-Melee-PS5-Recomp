#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run from the framework root with Clang and either system EGL development
# libraries or a headless Mesa installation under .local/egl-host/usr.
set -eu
ulimit -c 0
out=build/gl-check
export TMPDIR="$PWD/.local/tmp" EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true
mkdir -p "$out" "$TMPDIR"
rt=.local/gcn-recomp/runtime
inc="-DMELEE_INTERPOLATION -Igames/melee/src -Isrc -Iplatform -Iguest -I$rt -I$rt/gx -I$rt/gx/glad/include -I$out"
. tests/egl.sh
python3 -B tools/gl_patch.py "$out/gx_gl.cpp" "$out/shader_keys.h"
clang -std=gnu11 -O2 $inc -c "$rt/gx/glad/src/gl.c" -o "$out/gl.o"
clang -std=gnu11 -O2 $inc -c platform/gl_display.c -o "$out/display.o"
clang++ -std=c++20 -O2 $inc -ffunction-sections -fdata-sections -Wl,--gc-sections \
    tests/gl_render_test.cpp guest/gl_render.cpp "$out/gx_gl.cpp" "$rt/gx/shadergen.cpp" \
    "$out/gl.o" "$out/display.o" -lEGL -o "$out/render"
# First launch starts with no shader key file, then reopen its populated cache.
cache="$out/cache-$$.bin"
"$out/render" 480 "$cache"
"$out/render" 1440 "$cache"
"$out/render" 2160 "$cache"
# Pictures of the game fall back to glReadPixels without compute shaders.
MESA_GL_VERSION_OVERRIDE=3.3 "$out/render" 480 "$cache"
"$out/render" 2160 "$cache" native
