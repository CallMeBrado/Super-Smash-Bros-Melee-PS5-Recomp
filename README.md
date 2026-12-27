# Super Smash Bros. Melee for PS5

Experimental native homebrew build using the GameCube PS5 Recomp Framework
at revision 1126ab9. This port targets the North American GALE01 revision 2
disc only. The ISO and translated game code stay local.

## Online Play (beta)

Press **Options** on the title screen, then **Triangle** on the Main Menu.
Highlight **1v1** or **2v2**. Press **Cross** for a public match,
**Square** to host or **Triangle** to enter a six-digit private room code.
Choose a portrait and vote for a stage. Tied matches continue in Sudden Death.
Press **Square** on Zelda to switch to Sheik. Doubles requires four consoles
with one player on each. Choose **My Stats** to see your record.

Online Play connects to `melee.callmebrado.xyz` and shows your local
PS5 user name to the room. The service saves results using a separate key
for each local profile. See [online rules, records and testing](online/README.md)
before playing. Use the same build on every console.

## Widescreen

Fights default to 16:9. The renderer draws more of the stage to the left
and right with the same vertical view. Fighters, timers and damage numbers
retain their proportions. Menus, character selection and movies stay 4:3.

Hold the touchpad for one second and choose **Graphics → Widescreen**.
The change applies during gameplay and saves automatically. To start in
4:3, set `widescreen = 0` in `port-settings.ini`. An existing settings
file without that key uses 16:9.

## Frame interpolation

Hold the touchpad for one second and turn on **Graphics → Frame interpolation**.
This selects a 120 FPS cap. Restart if the display is running at 60 Hz.
The setting is off on a new install. A 60 Hz or lower cap disables it.
The FPS counter includes interpolated images and excludes repeats. The
debug overlay shows the original and extra rates separately.

The renderer matches moving 3D geometry between game updates. It can
skip an intermediate frame to prioritize game speed. Menus, movies and
the HUD keep their original cadence. See the [controls and timing notes](games/melee/README.md)
for latency and quality tradeoffs.

### Four-player tests at 3840 × 2160 and 120 Hz

| Exhibition | Original FPS | Interpolated per second | Rendered FPS | Lowest full second |
| --- | ---: | ---: | ---: | ---: |
| Fountain of Dreams, run 1 | 59.90 | 50.27 | 110.17 | 98.51 |
| Second fight, run 1 | 59.94 | 58.99 | 118.93 | 114.80 |
| Fountain of Dreams, run 2 | 59.30 | 43.20 | 102.51 | 80.64 |
| Second fight, run 2 | 59.94 | 58.63 | 118.56 | 111.83 |

The two runs used automatic four-fighter matches with cached shaders and
no captures. Each sample covered about 19 seconds of gameplay. The
first stage was requested in the benchmark. The game chose fighters and
the second stage. The match counter advanced at 59.94–60.01 steps per
second. Full-speed play can still have visible dips, especially during
busy effects. The original 60 FPS option remains available.

## Earlier 60 Hz widescreen results

At 3840 × 2160 and 60 Hz, the following in-fight samples were measured
with cached shaders. Classic used scripted input and recording ended mid-round.
The figures exclude transitions, screenshot windows and the following
window. A manual screenshot during Classic caused a 55 ms frame.

| Test | Measured gameplay | Average GX FPS | Longest frame interval |
| --- | ---: | ---: | ---: |
| Four-player exhibition A | 17.0 s | 59.94 | 18.6 ms |
| Four-player exhibition B | 17.0 s | 59.76 | 53.7 ms |
| Classic, first round | 78.1 s | 59.94 | 21.9 ms |

Matching-frame tests on the host showed geometry beyond both edges
without moving the center of the picture. Other stages and special
camera modes still need coverage.

## Earlier 4:3 baseline

On a 60 Hz display, the test console rendered the original 4:3 picture at
2880 × 2160 inside a 3840 × 2160 output. With a warmed shader cache,
a scripted Classic fight averaged **59.93 FPS** over 76.1 seconds.
The slowest measured second was 58.96 FPS. Four frame intervals exceeded
25 ms and the longest was 32.5 ms. Video retraces averaged 59.94 Hz.

| Test | Measured gameplay | Average GX FPS | Longest frame interval |
| --- | ---: | ---: | ---: |
| 1440p exhibition A | 19.0 s | 59.83 | 35.1 ms |
| 1440p exhibition B | 19.0 s | 59.94 | 19.0 ms |
| 2160p exhibition A | 19.0 s | 59.94 | 23.2 ms |
| 2160p exhibition B | 19.0 s | 59.94 | 22.8 ms |
| 2160p Classic, first round | 76.1 s | 59.93 | 32.5 ms |

Both automatic fights completed at each resolution. Classic was a
controller-scripted sample of Fox versus Yoshi. Recording ended mid-round.
The measurements count GX frames, excluding setup, scene transitions
and diagnostic captures. First-time shader compilation and menu changes
can hitch. One gameplay capture caused a 50 ms frame. Earlier builds
exited when a stage callback restored guest registers without unwinding
its native callers. The fixed build passed the callback test and these
console samples. Long sessions and other stages remain unverified.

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
The **System** tab also has a
**Notifications** switch and an **Updates** page.

**The port sends anonymous reports by default**: performance data, the
console model and system software version, a random installation ID and
periodic game screenshots. The maintainer can also watch a game live.
Those pictures are sent only while someone is watching and are never saved.
**System → Send anonymous logs** turns all of it off.
For offline measurements, set `anonymous_logs = 0` in `port-settings.ini`.

## Measurement

Use `python -B build.py build melee --benchmark` to include the local console
recorder. See [Melee controls and profiling](games/melee/README.md).
For a diagnostic run under Linux or WSL with the [EGL dependencies](docs/setup.md),
run `python3 -B build.py bench --seconds 30 --height 480 --snapshots 3,15,29`.
Omit screenshots and sampling for timings. To test the translated stage callback, sector saves and rendering, run `sh tests/check_melee.sh` with Clang, LLD, EGL and the original ISO available. The console and host have separate
memory cards. Keep the original guest clock for all measurements.

The [framework notes](docs/framework.md) describe the shared code, licenses
and original Pulse example. Framework code is GPL-3.0-or-later. The upstream
gcn-recomp runtime is MIT licensed. No commercial game data is included.
