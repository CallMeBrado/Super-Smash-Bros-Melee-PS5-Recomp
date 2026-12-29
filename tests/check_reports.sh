#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run after the Pulse host build. All transport tests use mocks or loopback.
set -eu
ulimit -c 0
export TMPDIR="$PWD/.local/tmp" PYTHONDONTWRITEBYTECODE=1
. tests/egl.sh
out=build/check/reports
mkdir -p "$out" "$TMPDIR"
flags="-O2 -Wall -Wextra -Werror -Isrc -Iplatform -Ibuild/pulse/gen"
clang -std=gnu11 $flags tests/diagnostics_test.c -o "$out/diagnostics"
"$out/diagnostics"
clang -std=gnu11 $flags -pthread tests/reports_test.c src/reports.c -o "$out/offline"
"$out/offline"
clang -std=gnu11 $flags -pthread -DGCF_HTTPS tests/reports_test.c src/reports.c -o "$out/worker"
"$out/worker"
clang -std=gnu11 -O2 -Isrc tests/jpeg_test.c -lm -o "$out/jpeg"
"$out/jpeg"
python3 -B tests/https_post_test.py

# Never link a real transport into the automated application test.
rt=.local/gcn-recomp/runtime
flags="$flags -I$rt/gx/glad/include -DGCF_HTTPS -DGCF_OPENGL -DGCF_GUEST"
for unit in tests/report_app.c src/app.c src/ui.c src/setup.c src/disc.c src/setup_view.c \
            src/texpack.c src/texpng.c src/reports.c platform/gl_display.c; do
    clang -std=gnu11 $flags -c "$unit" -o "$out/$(basename "$unit").o"
done
clang++ -std=c++20 -O2 -I"$rt" -c games/pulse/src/pulse.cpp -o "$out/pulse.o"
clang++ -pthread -Wl,--gc-sections -Wl,--wrap=fn_80004000 "$out"/*.o build/pulse/host/guest.a -lEGL -lm -o "$out/app"
python3 -B - <<'PY'
from pathlib import Path
import subprocess, tempfile
root=Path('build/check/reports')
with tempfile.TemporaryDirectory(dir=root) as tmp:
    folder=Path(tmp)
    (folder/'game.iso').write_bytes(Path('build/pulse/pulse.iso').read_bytes())
    (folder/'port-settings.ini').write_text('anonymous_logs = 1\nfps_counter = 1\ndebug_info = 1\n')
    subprocess.run([root/'app', folder, root/'pulse.rgb'], check=True, timeout=40)
PY
