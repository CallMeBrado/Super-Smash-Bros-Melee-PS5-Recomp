# Adding a title

Start with one uncompressed, single-disc GameCube ISO and the matching DTK function map. A disc alone identifies the executable. The function map tells the recompiler how to split it into functions. Build only with trusted analysis inputs, since steering files and native adapters can contain code.

## 1. Inspect and initialize

```powershell
python -B build.py inspect ".local/inputs/my-game/game.iso"
python -B build.py init my-game --name "My Game" --title-id PPSA98993 --iso ".local/inputs/my-game/game.iso"
```

This writes `games/my-game/game.toml` and a short README. The original ISO stays in place. The initializer remembers its absolute path in ignored `.local/inputs/my-game/paths.json`. You can pass `--symbols` and `--tables` at initialization or supply them for an individual build.

Choose an unused homebrew title ID and keep it stable through updates. The CLI rejects duplicates within this checkout. It cannot check other titles installed on the console. Change `version` in the profile for updates. The disc number and revision are zero-based bytes from the ISO header. The fingerprint covers the DOL header through the last section. It does not cover unrelated assets or padding at the end of the disc.

Before a network test, add the generated `report_project` key to the collector allowlist. See [Player Logs](reporting.md) for defaults and delivery checks.

## 2. Supply analysis and generate C

| Local file | Purpose |
| --- | --- |
| `.local/inputs/my-game/symbols.txt` | Required DTK map with addresses and nonzero function sizes, including the executable entry point |
| `.local/inputs/my-game/recomp/` | Optional steering tables for this exact executable |
| `.local/inputs/my-game/icon0.png` | Optional 512 × 512 PS5 icon. A geometric icon is generated otherwise |
| `.local/inputs/my-game/launch.dds` | Optional 3840 × 2160 BC7 texture for the PS5 launch splash |
| `.local/inputs/my-game/shader_keys.bin` | Optional shader keys for the pinned GX renderer |

To prepare launch artwork, use FFmpeg to produce one 3840 × 2160
RGBA8 frame. This example keeps a 16:9 source intact. Fit narrower
artwork to a 16:9 canvas first to preserve its proportions.

```powershell
ffmpeg -i splash.png -vf "scale=3840:2160:flags=lanczos" -frames:v 1 -pix_fmt rgba -f rawvideo .local/launch.rgba
python -B -m tools.launch_art my-game .local/launch.rgba
```

The conversion uses `etcpak` (tested with 0.9.15). Future builds read
the local `launch.dds` directly and install matching `sce_sys/pic0.dds`
and `sce_sys/pic1.dds`. Keep the art files local. A fresh checkout
uses the default icon and omits the custom splash until they are supplied.

[Pulse's symbol map](../games/pulse/symbols.txt) demonstrates the format. A full game generally needs thousands of entries and more analysis. Steering files supported by the pinned recompiler include `names.txt`, `hle.txt`, `special_calls.txt`, `patches.txt`, `idle.txt` and `steps.txt`. Supply them only when applicable. Recheck all addresses after changing revisions.

```powershell
python -B build.py prepare my-game
```

Inspect generator warnings and `build/my-game/gen/recomp_funcs.h`. Correct missing entry points, unresolved branches and unimplemented operations before relying on gameplay. Keep changes in the profile, adapters or analysis inputs. Edits to generated files are overwritten on the next build.

This workflow targets the main DOL. Games that stream executable modules, use uncommon hardware or need different timing or OS behavior may require extensions to the pipeline. The builder rejects stale DOL sidecars.

## 3. Add native adaptations

Place C or C++ sources in `games/my-game/src/`. The compiler includes them only in this title. Declare each hook address in the profile's `wrap` array and define its C-linkage wrapper. For example, the Pulse profile declares `wrap = [0x80004000]`.

```cpp
#include "recomp.h"

extern "C" void __real_fn_80004000(CPU *);
extern "C" void __wrap_fn_80004000(CPU *cpu) {
    __real_fn_80004000(cpu);
}
```

Use eight uppercase hex digits matching the generated name. Linker wrapping intercepts references from other object files, including the dispatch table. A direct call compiled in the same source unit can bypass it. [Pulse](../games/pulse/src/pulse.cpp) shows a working adapter.

The `buttons` array maps GameCube A, B, X, Y, Z, L, R, Start, Up, Right, Down and Left in that order. Use twelve distinct DualSense names from [tools/game.py](../tools/game.py). Existing saved remaps take priority over new defaults.

## 4. Build and check

```powershell
python -B build.py build my-game
python -B build.py verify my-game
```

The installer ZIP is assembled from an explicit file list. It excludes the game image, local configuration, save data, texture packs and logs. The executable contains the translated program, so keep development packages private.

On a homebrew PS5, use a registered local user. First boot looks for `/app0/game/game.iso` and then `/data/gcf-<lowercase-title-id>/game.iso`. The setup page opens when neither file matches. Use the address and code shown on the TV. The setup listener uses plain HTTP on an available port from 8080 through 8089. Use a trusted LAN and leave the port off the public internet.

Verify a first frame, controls, sound and at least one save/relaunch cycle before increasing resolution. The title directory under `/data` holds `boot.log`, `platform.log`, `port-settings.ini` and `profiles/<local-user-id>/memcard_a.raw`. Save backups are updated after opening a valid primary. If a primary is malformed, preserve both files for inspection. A missing primary can recover from a valid backup.
