#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# From the repository root on Linux or WSL. No console or commercial files required.
set -eu
ulimit -c 0
export TMPDIR="$PWD/.local/tmp" PYTHONDONTWRITEBYTECODE=1
mkdir -p "$TMPDIR" build/check
. tests/egl.sh
python3 -B tools/embed_setup.py --check
python3 -B tests/profile_test.py
python3 -B tests/setup_test.py
python3 -B build.py smoke --capture
rt=.local/gcn-recomp/runtime
tmp=build/check
flags="-O2 -Wall -Wextra -Werror -Isrc -Iguest -Iplatform -I$rt -Ibuild/pulse/gen"
clang -std=gnu11 $flags -DGCF_GUEST tests/shell_test.c src/app.c src/ui.c src/reports.c -o "$tmp/shell"
"$tmp/shell"
clang++ -std=c++20 $flags tests/pads_test.cpp -o "$tmp/pads"
"$tmp/pads"
clang++ -std=c++20 $flags tests/save_test.cpp build/pulse/host/guest.a -Wl,--gc-sections -o "$tmp/saves"
"$tmp/saves"
sh tests/check_reports.sh
sh tests/gl_render.sh
clang++ -std=c++20 $flags -I$rt/gx -I$rt/gx/glad/include tests/hd_retry_test.cpp build/gl-check/gl.o -o "$tmp/hd"
"$tmp/hd"
echo "GameCube PS5 framework host checks passed"
