#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Linux / WSL. Uses the locally supplied GALE01 disc and isolated host card.
set -eu
ulimit -c 0
mkdir -p build/check .local/tmp
export TMPDIR="$PWD/.local/tmp" PYTHONDONTWRITEBYTECODE=1
. tests/egl.sh
python3 -B tests/melee_perf_test.py
clang++ -std=c++20 -pthread -O2 -Wall -Wextra -Werror -I.local/gcn-recomp/runtime -Igames/melee/src \
    games/melee/src/interpolate.cpp tests/120hz/matcher_test.cpp -o build/check/120hz
build/check/120hz
clang -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Isrc -Iplatform -Ibuild/melee/gen \
    -DMELEE_ONLINE tests/arena_client_test.c src/arena_client.c src/arena_art.c src/ui.c -o build/check/arena-client
build/check/arena-client
clang -std=gnu11 -O2 -Wall -Wextra -Werror -Isrc src/arena_art.c tests/arena_art_test.c -o build/check/arena-art
build/check/arena-art ./*.iso
python3 -B build.py bench --seconds 6
clang -std=gnu11 -O2 -Wall -Wextra -Werror -Isrc -Iplatform -Ibuild/melee/gen \
    -DGCF_GUEST -DMELEE_WIDESCREEN -DMELEE_INTERPOLATION tests/shell_test.c src/app.c src/ui.c src/reports.c \
    -o build/check/melee-settings
build/check/melee-settings
clang -std=gnu11 -O2 -Isrc -ffunction-sections -fdata-sections -c src/texpack.c -o build/check/pack.o
clang -std=gnu11 -O2 -Isrc -ffunction-sections -fdata-sections -c src/texpng.c -o build/check/png.o
clang++ -std=c++20 -fuse-ld=lld -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Igames/melee/src -I.local/gcn-recomp/runtime -Wl,--gc-sections -Wl,--wrap=fn_8034056C -Wl,--wrap=fn_80322840 -pthread tests/melee_jump_test.cpp games/melee/src/melee_jump.cpp games/melee/src/depth.cpp build/melee/host/guest.a build/check/pack.o build/check/png.o -lEGL -o build/check/guest-jump
build/check/guest-jump
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Isrc -Iguest -I.local/gcn-recomp/runtime -DMELEE_COUNT_SYNCS -Wl,--wrap=fsync -fuse-ld=lld -Wl,--gc-sections tests/melee_card_test.cpp build/melee/host/guest.a -pthread -o build/check/card-main && build/check/card-main
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Isrc -Iguest -I.local/gcn-recomp/runtime tests/save_test.cpp build/melee/host/guest.a -Wl,--gc-sections -o build/check/card-base && build/check/card-base
sh tests/gl_render.sh
echo "Melee guest, sector and renderer tests passed"
