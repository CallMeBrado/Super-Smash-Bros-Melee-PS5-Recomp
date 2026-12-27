# Melee controls and profiling

The defaults map A/B/X/Y to Cross/Circle/Square/Triangle, Start to Options,
Z to R1, L/R to the analog triggers, and C-stick to the right stick.
The default is a 16:9 fight camera at a 60 Hz cap. For the original
framing, set **Graphics → Widescreen** to **Off**. The host benchmark
has the same default. Use `python3 -B build.py bench --standard` for 4:3.

**Options → Sound** in the original game remembers Mono or Stereo for the
PS5 user who launched the game. Stereo is the default. Mono sends the same
mix to the left and right channels, including during the opening movie.
The one-byte `sound-mode.bin` preference lives next to that user's
`memcard_a.raw` and persists through application updates.

The renderer recognizes GALE01's full-size battle projection by its
near and far planes. It scales both horizontal projection coefficients
by 3/4 before clipping. The original 4:3 image occupies the middle 75%
of the 16:9 view. Shadow maps and other small offscreen passes keep their
own coordinate systems. The game still uses its original camera logic
and combat boundaries.

Builds compiled with `--benchmark` or `--test-120` include the test harness. When
reporting is off, place a `benchmark.once` file in `/data/gcf-ppsa98994/`
before launch. For a measurement with real input, use a single line such
as `120` for a two-minute run. Duration must be 5–300 seconds.

Optional additional lines hold the first and last original game frame numbers
and a hexadecimal DualSense mask, optionally followed by the left stick X/Y bytes (128 centered), separated by spaces. For example,
`130 140 4000` presses Cross from frame 130 through 140. Only use scripts
on a test card since they can select menu actions. Physical button input
or a left stick movement cancels automation.

The PS5 writes `perf.csv` locally. Divide GX, VI and output counts by
the window duration in seconds to distinguish new guest frames, clock
progress and display updates. Frame intervals are in microseconds. During a
test `capture.once` requests a single 480×270 frame at `capture.ppm`.
Discard rows marked as captures from timing comparisons. No capture or
script runs on an ordinary launch.

Host input scripts for `build.py bench --input` use milliseconds relative
to the first GX frame, a hexadecimal mask, and optionally six decimal bytes
for left X/Y, right X/Y and L2/R2. Add a later zero-mask row to release.

The scene columns record the guest scene at GXCopyDisp and, when relevant,
the match controller's frame count. Both scene fields are hexadecimal.

| Major / minor | Scene |
| --- | --- |
| 00 / 00 | Title |
| 01 / 00 | Menu |
| 02 / 00, 01, 02 | VS character select, stage select, fight |
| 03 / 01 | Classic first fight |
| 18 / 00 | Opening movie |
| 18 / 01, 03 | CPU exhibition fights |
| 18 / 02, 04, 05 | Title loop, tutorial, special movie |
| 1c / 02 | Training fight |

The match frame count is sampled on the guest thread. It can be a few
frames ahead of display. Measure differences inside a scene and exclude
the transition windows when comparing steady-state rates.

To repeat the two automatic fights with an existing card, set the cap to
60 and use the following contents in the one-shot file. It requests two
minutes and presses Start during the opening. Stop the test if the
first-run prompt is still visible. With a physical pad, leave the sticks
centered and the buttons released.

```text
120
180 194 8
```

Use `python -B tools/melee_stats.py path/to/perf.csv` on a local copy.
The summary uses elapsed time. It excludes non-match rows, the first
sample of each fight, windows shorter than 950 ms, and windows containing
or immediately following a diagnostic capture. A cut-short segment does
not count as a completed fight. Each run can pick different stages and
fighters.

For the Classic controller test, use the [sample input](../../tests/classic-input.txt)
as the one-shot file. It expects a previous save, default controls, default
menu selections, and the starting roster. It moves the cursor with the
left stick, presses Cross and Start, then sends a few gameplay inputs.
This can create progress on the active user's card. Check for scene 03/01
before interpreting its measurements.

The runtime charges one time-base tick per translated loop back edge for
Melee. This leaves enough virtual CPU work between video interrupts for
heavier four-player frames. It does not change the 59.94 Hz VI target,
the wall-clock pace or the game's frame step. Benchmark builds also log
guest return addresses and registers to `fatal.txt` on runtime errors.
Keep these logs on the development machine.

## Frame interpolation at 120 Hz

Hold the touchpad for one second, then open **Graphics → Frame interpolation**.
Turning it on also selects the 120 FPS cap. Restart if the display is
running at 60 Hz. On a 120 Hz display you can switch interpolation off
and on during play. Selecting a lower cap disables it. Turning it off
leaves the cap alone so you can compare both paths at the same refresh.
The ordinary default is 60 FPS with interpolation off.

A display-thread counter reports new game frames plus intermediate
frames. **System → Debug info** breaks that into GAME and INTERP rates
alongside VI and OUT. Repeated images count toward OUT only. The game
continues to process inputs and physics on its own schedule. An extra
image can add a refresh of latency. For competitive play, use the off
setting if you prefer original frame delivery.

A worker matches geometry from neighboring game frames. The GL thread
retains the original index buffer and can reuse identical shadow and
reflection passes. It draws the intermediate positions only when a pair is
ready in time. HUD elements, unmatched objects and menus keep their
original cadence. At 4K the visible render area is 3840 × 2160.
While interpolation is active, a 256 × 256 R4 shadow mask can use 3×
supersampling instead of 6×, so shadow edges can look slightly softer.

For timed tests use `python -B build.py build melee --benchmark`. Set
`frame_cap = 120` and `frame_interpolation = 1` in the test settings
before launch and verify the reported display refresh. The older
`--test-120` shortcut selects benchmark defaults for a new profile.
A benchmark-only `stage.once` containing `2` asks for Fountain of Dreams
in the first automatic fight, if selectable. Place it alongside
`benchmark.once` before launching. The normal build ignores both markers.

Use `python -B tools/melee_stats.py --display --playing path/to/perf.csv`.
`gx` counts original frames, `midpoints` counts extra renders, `eligible`
counts candidates and `output` counts all swaps. A one-second window
can contain a transition. The summary excludes the first window of
each fight and screenshot windows with their immediate successors.

### Earlier prototype measurements

The console negotiated 120 Hz at both resolutions. Without interpolation,
the two 4K exhibition fights averaged 59.94 original game frames per
second, with 118.93 and 119.56 buffer swaps per second. Repeated frames
accounted for the difference.

| Experimental test | Sample | Original FPS | Added FPS | Rendered FPS | Lowest full window |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4K scripted Classic | 66.1 s | 59.94 | 59.53 | 119.47 | 116.90 |
| 4K exhibition A | 19.1 s | 55.40 | 27.62 | 83.02 | 77.75 |
| 4K exhibition B | 19.1 s | 59.96 | 55.98 | 115.94 | 101.61 |
| 1440p exhibition A | 19.0 s | 59.94 | 56.58 | 116.52 | 110.77 |
| 1440p exhibition B | 19.1 s | 59.94 | 52.55 | 112.49 | 104.33 |

These were widescreen tests with cached shaders and no captures. Classic
was sampled mid-round. Exhibition lineups and stages can vary between
runs. The match counter averaged 59.76 to 60.02 steps per second, even
in the 4K run where original frame delivery fell to 55.40 FPS. This checks
game speed only. Frame-perfect input timing, motion accuracy and
competitive parity remain unverified.

## Online VS ending check

The benchmark build accepts two extra one-launch files alongside
`benchmark.once` with reporting disabled. Put 2 or 4 in `arena.once`
for a scripted private room using the separate ConsoleTest profile.
Add `arena-victory.once` containing 1 to drive P1 offstage or W to leave
P1 neutral for a test against opponents who walk off. The harness saves
five local game-only frames and a scene, seat and vote trace. Use the
same room code for the other test clients. Check for scene 02/04 followed
by page 6, native 0, same 1, full seat count and new votes. The last
presented scene may remain 02/04 while the lobby pauses guest drawing.
To force a timed draw, add `arena-sudden.once` before launching with
the above three files. Connect matching diagnostic peers using protocol
2T. These private tests use an isolated set of records and a six-second
regulation round. Keep all players neutral until Sudden Death. During
scene 02/03 the trace should show `sudden=1` and `at300=3` in singles or
`at300=f` in full doubles. XP must remain unchanged until a win. The test
adds captures of time-up, the Sudden Death banner and the live round.

The release build omits this harness.

## Local stage previews

Melee can display high-resolution stage renders in offline Stage Select,
online voting and the online loading screen. The optional cache lives at
`/data/gcf-ppsa98994/stage-previews-v1.bgra` on PS5. It is read once
before the game starts. Keep it with your own game data through updates.
Missing or incomplete files fall back to the original thumbnails. Removing
only this cache and relaunching restores the disc previews.

To regenerate your own cache, run the Linux host benchmark first to build
the guest and its host objects. Use a local revision 2 disc and an isolated
host test memory card that can reach the opening movie without a prompt.
The tool copies the card into a separate directory for each stage.

```sh
bash tools/render_stages.sh "/path/to/GALE01.iso" build/melee/host/data/profiles/00000001/memcard_a.raw
```

The renderer runs offline and captures 29 VS stages without players or
HUD. It uses the original fixed camera with framing adjustments for the
landscape cards. The six voting stages are 960×540. Other stages use
640×360. Offline replacement uses a center crop at the original tile
aspect ratio. This changes the artwork only, leaving unlock requirements,
selection borders and the random tile under the game's control.

Copy `build/maps/stage-previews-v1.bgra` (33,638,408 bytes) to the PS5
data path above and relaunch. The generated file contains disc-derived
images. Keep it local and out of packages, Git and public releases.
