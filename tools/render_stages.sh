#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run from the project root on Linux/WSL after the Melee host benchmark.
set -euo pipefail
ulimit -c 0
export TMPDIR="$PWD/.local/tmp" LP_NUM_THREADS=3
. tests/egl.sh
d=build/maps
host=build/melee/host
rt=.local/gcn-recomp/runtime
mkdir -p "$d" "$TMPDIR"
if (( $#!=2 )); then
    echo "Usage: bash tools/render_stages.sh disc.iso isolated-host-card.raw" >&2
    exit 2
fi
iso=$1
card=$2
[[ -f "$iso" && -f "$card" && -r "$host/guest.a" ]] || exit 2
wrap=()
for id in 800198E0 8001CDB4 801A55EC 8016E934 801B15C8 8016EBC0 801B1688 801B16C8 8015D00C 8034056C 80322840 8039069C 800872BC 80080E18; do
    wrap+=("-Wl,--wrap=fn_$id")
done
clang++ -std=c++20 -fuse-ld=lld -pthread -O2 -fno-exceptions -fno-rtti \
    -Wl,--gc-sections -DMELEE_ONLINE -Isrc -Iguest -Iplatform -Ibuild/melee/gen \
    -I"$rt" -I"$rt/gx/glad/include" -Igames/melee/src "${wrap[@]}" \
    tools/stage_render.cpp games/melee/src/{arena,melee_jump,depth}.cpp \
    "$host/guest.a" "$host"/obj/{disc,texpack,texpng,gl_display,arena_stages}-*.o \
    -lEGL -o "$d/stage-render"

ids=({2..20} {22..25} {27..32})
render() {
    local id=$1 dir="$d/stage-$1"
    mkdir -p "$dir/profiles/00000001"
    cp "$card" "$dir/profiles/00000001/memcard_a.raw"
    "$d/stage-render" "$iso" "$dir" "$id" "$dir/image.bgra" >"$dir/render.log" 2>&1
    echo "Rendered stage $id"
}
pids=()
for id in "${ids[@]}"; do
    render "$id" &
    pids+=("$!")
    if (( ${#pids[@]} == 4 )); then
        for pid in "${pids[@]}"; do wait "$pid"; done
        pids=()
    fi
done
for pid in "${pids[@]}"; do wait "$pid"; done
file="$d/stage-previews-v1.bgra"
{
    printf 'GALE01\002\001'
    for id in "${ids[@]}"; do cat "$d/stage-$id/image.bgra"; done
} >"$file.part"
mv "$file.part" "$file"
echo "Local cache written to $file"
