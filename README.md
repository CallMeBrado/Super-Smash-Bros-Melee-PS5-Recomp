# Super Smash Bros. Melee for PS5

Experimental native homebrew build using the GameCube PS5 Recomp Framework
at revision 1126ab9. This port targets the North American GALE01 revision 2
disc only. The ISO and translated game code stay local.

## Build on Windows

Place your uncompressed ISO at the root of this folder. Stage the PS5
[toolchain](docs/setup.md), then run these commands from PowerShell.

```powershell
python -B build.py fetch
python -B build.py doctor
python -B build.py build melee -j 12
python -B build.py verify melee
```

The first build verifies the disc, downloads the [pinned DTK metadata](https://github.com/doldecomp/melee/tree/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/config/GALE01),
checks its SHA-256 and derives the scheduler hints from the DOL. Later builds
reuse the map in `.local/inputs/melee`. Use `--iso` to select a specific file.
The generator reports one external branch in `__OSDBJump`, a debug vector.

The title folder is `build/melee/setup/PPSA98994`. Check the ID is free
before a first install. Setup accepts the matching ISO through the console's
local web page. Runtime files are under `/data/gcf-ppsa98994/`. Hold the
touchpad for one second for settings. See [reporting controls](docs/reporting.md).
For offline measurements, set `anonymous_logs = 0` in `port-settings.ini`.

## Measurement

Use `python -B build.py build melee --benchmark` to include the local console
recorder. See [Melee controls and profiling](games/melee/README.md).
For a diagnostic run under Linux or WSL with the [EGL dependencies](docs/setup.md),
run `python3 -B build.py bench --seconds 30 --height 480 --snapshots 3,15,29`.
Omit screenshots and sampling for timings. The console and host have separate
memory cards. Keep the original guest clock for all measurements.

The [framework notes](docs/framework.md) describe the shared code, licenses
and original Pulse example. Framework code is GPL-3.0-or-later. The upstream
gcn-recomp runtime is MIT licensed. No commercial game data is included.
