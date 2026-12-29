# Super Smash Bros. Melee for PS5

Play Melee with up to four players on one PS5, or go online for **1v1 or 2v2**.
This unofficial native port adds widescreen battles, remappable DualSense controls,
rendering up to 4K and optional frame interpolation for 120 Hz displays.

**You need a homebrew-enabled PS5 and your own uncompressed North American
GameCube ISO** (`GALE01`, disc 1, revision 2). Other regions and revisions
are unsupported.

[Install](#install-and-play) · [Controls](#dualsense-controls) · [Online play](#online-play) · [Graphics](#graphics-and-texture-packs) · [Saves](#saves-and-updates) · [Build](#build-from-source)

> [!IMPORTANT]
> **Reporting is on by default.** The port sends performance data and periodic
> game screenshots. It also lets the maintainer watch gameplay through Live View
> without an on-screen indicator. [How to turn it off before first launch](#reporting-and-live-view).

[**Download v1.0.0 for PS5**](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/download/v1.0.0/PPSA98994-1.0.0.zip) · [Release notes](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/tag/v1.0.0) · [SHA-256 checksum](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/download/v1.0.0/SHA256SUMS)

## Screenshots

| [![Four fighters scramble for coins on Fountain of Dreams](https://github.com/user-attachments/assets/683cc159-1afd-4766-9426-22fc58633a58)](https://github.com/user-attachments/assets/683cc159-1afd-4766-9426-22fc58633a58) | [![A four-fighter battle across the dock and the swimming turtle on Great Bay](https://github.com/user-attachments/assets/720be7a8-f770-482f-af32-6edf3dfbca64)](https://github.com/user-attachments/assets/720be7a8-f770-482f-af32-6edf3dfbca64) |
| :---: | :---: |
| **Fountain of Dreams** | **Great Bay in widescreen** |
| [![Four fighters at 300% as Sudden Death begins on Dream Land](https://github.com/user-attachments/assets/68dd1852-821d-4e99-83e5-d50fbe4eeb2a)](https://github.com/user-attachments/assets/68dd1852-821d-4e99-83e5-d50fbe4eeb2a) | [![Fox and Marth begin their team victory animation](https://github.com/user-attachments/assets/21ffc1cb-05bc-4d23-8801-541b61a9091f)](https://github.com/user-attachments/assets/21ffc1cb-05bc-4d23-8801-541b61a9091f) |
| **Online Sudden Death** | **Doubles victory** |

Captured on PS5. These 480×270 previews show the game without the port overlays.

## Install and play

1. Extract the PS5 ZIP into `/data/homebrew/`. Check that the executable is at
   `/data/homebrew/PPSA98994/eboot.bin` and that no other game uses that title ID.
   If you have a source checkout, [build the ZIP first](#build-from-source).
2. Run **ShadowMountPlus** and launch Melee as the registered PS5 user who
   will own the save.
3. On a phone or computer on the same trusted network, open the address on
   the TV. Enter the six-digit code, choose your ISO and select **Send to PS5**.
   You can add an optional texture ZIP in the same step.
4. Melee starts automatically after the disc passes verification. Choose
   **Yes** when the game offers to create Game Data. Later launches skip
   the upload as long as the verified disc stays in place.
5. Press **Options** at the title screen. For local multiplayer, sign each
   additional controller into a separate PS5 user and choose **VS. Mode**.

**First launch uses 480p and a 60 FPS cap.** To raise the resolution,
hold player one's touchpad for one second, change **Graphics → Render resolution**
and restart Melee.

## DualSense controls

| DualSense | GameCube | In a match |
| --- | --- | --- |
| Left stick | Control Stick | Move and aim |
| Right stick | C-stick | Smash attacks in VS. Mode |
| Cross | A | Attack |
| Circle | B | Special move |
| Square / Triangle | X / Y | Jump |
| L2 / R2 | L / R | Analog shield and dodge |
| R1 | Z | Grab |
| Options | Start | Pause offline |
| D-pad | D-pad | Directional input |

Hold the **touchpad for one second** outside Online Play to open port
settings. Use **L1 / R1** to change tabs. **Controls** lets you remap
buttons, swap sticks and adjust trigger sensitivity. **Play** contains
master volume and left-stick settings. Changes save automatically.

## Online play

**Beta · One fighter per console.** Use the same build on every PS5.
Press **Triangle** on the top-level **Main Menu**, then highlight
**1v1** or **2v2**. Doubles requires four consoles.

| To play | Press |
| --- | --- |
| Find a public match | **Cross** |
| Host a private room | **Square**, choose your fighter, then share the six-digit code |
| Join a friend | **Triangle** in the same mode as the host, then enter the code |

Confirm your fighter with **Cross**. Press **Square** on Zelda
to switch to Sheik. In doubles, Square also lets you switch teams in the
lobby if the other team has space.

- **Vote for a stage.** Use the D-pad and Cross to vote or change your vote.
  Each room gets four random choices. Once the room fills, the vote closes
  when everyone has voted or after 12 seconds. The stage with the most votes wins.
  The server breaks voting ties at random.
- **Fight.** Three stocks, no items and a five-minute limit. Remaining stocks
  decide the winner when time runs out. If stocks are even, the side with
  less damage across its surviving fighters wins. An exact tie or simultaneous
  final KO starts Sudden Death on the same stage with one stock and 300% damage.
- **Stay for another round.** After the original victory animation and results,
  everyone returns to the same room for another vote. Private codes, seats
  and fighter picks carry over. Press **Circle** in the lobby to leave.
  Holding **Options** for 1.5 seconds during a fight can forfeit the match.
- **Check your record.** Open **My Stats** for wins, losses, KOs, falls,
  XP and level. The server records one result per match, including tiebreaks.

Online Play connects to `melee.callmebrado.xyz`. Other players see your
local PS5 user name, fighter, level and record. The relay uses five frames
of input delay (about 83 ms). A slow connection can stall everyone.
Rollback and mid-match reconnection are unavailable.

[Online rules, privacy, testing and server setup](online/README.md)

## Graphics and texture packs

| Setting | What to expect |
| --- | --- |
| **Graphics → Widescreen** | On by default. Fights show more of the stage on both sides. Original menus and movies keep their 4:3 framing. |
| **Graphics → Render resolution** | Choose 480p through 2160p. Restart to apply. |
| **Graphics → Frame interpolation** | Targets up to 120 FPS on a 120 Hz display. Enabling it sets the cap to 120. Restart if the display is still at 60 Hz. |
| **Graphics → Anti-aliasing / Sharpness** | Adjust edge smoothing and detail during play. |
| **System → FPS counter / Debug info** | The counter includes interpolated frames. Debug info separates the original and added rates. Repeated images are excluded from the counter. |

Interpolation is off by default. Inputs and physics still run at about 60
updates per second. Extra frames can add latency, and busy scenes can fall
below 120 FPS. For the original timing, keep interpolation off.

**HD textures** are optional. Use a compressed Dolphin texture ZIP with
BC7 DDS or PNG files. To add or replace a pack later, open
**System → Upload texture pack**, follow the TV instructions, enable **Graphics → HD textures**
and restart. [High-resolution stage previews](games/melee/README.md#local-stage-previews)
use a separate cache you can generate from your own disc.

## Saves and updates

**Keep `/data/gcf-ppsa98994/` when updating.** It holds the ISO, settings,
optional textures and profiles. Close Melee and back up this folder, then
replace the application files in `/data/homebrew/PPSA98994/`.

Each registered PS5 user has a folder under `profiles/` inside the data folder.

| File | What it keeps |
| --- | --- |
| `memcard_a.raw` and `memcard_a.raw.bak` | Melee game data and the memory card backup |
| `sound-mode.bin` | The original game's **Options → Sound** choice of Mono or Stereo |
| `arena.key` | Private credential for that user's online record. Keep it secret. Signing into PSN elsewhere won't recover it. |
| `fighter.ini` | Last fighter selected online |

**System → Updates** checks for releases and shows release notes. It does
not install updates. Use the [GitHub Releases page](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases)
for packaged builds.

## Reporting and Live View

**System → Send anonymous logs** controls performance reporting, screenshots
and Live View for all users of this installation. It defaults to **On**.

- **Before first launch**, create `/data/gcf-ppsa98994/port-settings.ini`
  with the line `anonymous_logs = 0` to start with reporting off.
- **In game**, hold the touchpad for one second, press **L1** from Graphics
  to reach **System**, and turn **Send anonymous logs** off. This also
  disables notices and update checks. Online multiplayer still works.
- **Upgrading from an earlier build?** The old `game_screenshots` setting
  no longer controls image sharing. Turn off **Send anonymous logs** to
  stop both screenshots and live pictures.

With reporting on, `logs.callmebrado.xyz` receives performance data,
console model, system software version, a random installation ID and a new
session ID per launch. The installation ID links sessions. The server
stores periodic 480×270 game screenshots. In-game text and names may appear.

If Live View is enabled on the dashboard, the maintainer can view the game
at up to 720p and 15 FPS. **There is no viewing indicator on the PS5.**
The feed can continue for about 20 seconds after the viewer leaves. The collector
keeps the latest live frame in memory. Images exclude setup, port settings,
errors, Online Play and the PS5 system interface. Audio is excluded.

[Reporting details, intervals and controls](docs/reporting.md)

## Performance and test coverage

On a PS5 with a warm shader cache, four-player exhibitions at 4K averaged
**59.76–59.94 original FPS** at 60 Hz. With interpolation enabled at 120 Hz,
four separate samples averaged **102.51–119.47 rendered FPS**. Effects-heavy
scenes can dip lower. First-time shader compilation can cause brief pauses.

Online tests used one PS5 and up to three independent clients on a computer.
They covered singles, doubles, Sudden Death, victory animations, rematches
and returning to stage voting. Four physical PS5 consoles and long sessions
over distant networks still need testing.

<details>
<summary>PS5 performance measurements by resolution and mode</summary>

### Four-player exhibitions at 3840 × 2160 and 120 Hz

| Exhibition | Original FPS | Added frames/s | Rendered FPS | Lowest full second |
| --- | ---: | ---: | ---: | ---: |
| Fountain of Dreams, run 1 | 59.90 | 50.27 | 110.17 | 98.51 |
| Second fight, run 1 | 59.94 | 58.99 | 118.93 | 114.80 |
| Fountain of Dreams, run 2 | 59.30 | 43.20 | 102.51 | 80.64 |
| Second fight, run 2 | 59.94 | 58.63 | 118.56 | 111.83 |

Each sample covered about 19 seconds with cached shaders and no captures.
The benchmark selected Fountain of Dreams first. The game chose the other
stage and the fighters. The match counter advanced at 59.94–60.01 steps
per second.

### Widescreen at 3840 × 2160 and 60 Hz

| Test | Gameplay measured | Average game FPS | Longest frame |
| --- | ---: | ---: | ---: |
| Four-player exhibition A | 17.0 s | 59.94 | 18.6 ms |
| Four-player exhibition B | 17.0 s | 59.76 | 53.7 ms |
| Classic, first round | 78.1 s | 59.94 | 21.9 ms |

Classic used scripted input and the recording ended mid-round. The
measurements exclude transitions, screenshot windows and the following
window. A manual screenshot during Classic caused a 55 ms frame.

### Earlier 4:3 baseline at 60 Hz

| Test | Gameplay measured | Average game FPS | Longest frame |
| --- | ---: | ---: | ---: |
| 1440p exhibition A | 19.0 s | 59.83 | 35.1 ms |
| 1440p exhibition B | 19.0 s | 59.94 | 19.0 ms |
| 2160p exhibition A | 19.0 s | 59.94 | 23.2 ms |
| 2160p exhibition B | 19.0 s | 59.94 | 22.8 ms |
| 2160p Classic, first round | 76.1 s | 59.93 | 32.5 ms |

At 2160p the original 4:3 picture occupied 2880 × 2160 pixels inside the
3840 × 2160 output. Both automated exhibitions completed at each resolution.
The Classic sample covered Fox versus Yoshi. It excluded setup, transitions
and diagnostic captures.

</details>

## Build from source

On Windows, follow the [toolchain setup](docs/setup.md) to install the
dependencies and configure `.local/guest.json`. Place your own uncompressed
ISO in the repository root. Run these commands in PowerShell.

```powershell
python -B build.py fetch
python -B build.py doctor
python -B build.py build melee -j 12
python -B build.py verify melee
```

The output is `dist/PPSA98994-01.000.000.zip` with a SHA-256 checksum.
The unpacked title is under `build/melee/setup/PPSA98994/`.

Use `--iso` on the build command to select a specific file. The first build
verifies the disc and [pinned Melee function map](https://github.com/doldecomp/melee/tree/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/config/GALE01),
then derives the scheduler hints from the executable. Later builds reuse
the map in `.local/inputs/melee/`. The generator reports one external branch
in `__OSDBJump`, a debug vector.

<details>
<summary>Tests and profiling</summary>

For a local Linux or WSL check, install the [EGL dependencies](docs/setup.md#linux-or-wsl-checks)
and run `sh tests/check_melee.sh` with Clang, LLD and the original ISO available.
The host and console use separate memory cards.

For a host run with diagnostic screenshots, use
`python3 -B build.py bench --seconds 30 --height 480 --snapshots 3,15,29`.
Omit snapshots and sampling when measuring performance.

Use `python -B build.py build melee --benchmark` for a local console
recorder build. Disable reporting first. See the [Melee profiling guide](games/melee/README.md)
for controls, timing, the scripted tests and how to interpret the results.

</details>

## Credits and license

Built with the [GameCube PS5 Recomp Framework](docs/framework.md) at
revision `1126ab9`, [gcn-recomp](https://github.com/ethannicholas/gcn-recomp)
and the function map from
[doldecomp/melee](https://github.com/doldecomp/melee). Framework code is licensed under [GPL-3.0-or-later](LICENSE).
The upstream runtime uses the [MIT license](docs/GCN-LICENSE.txt).
See [third-party notices](docs/setup.md#notices) for additional components.

This is an unofficial fan project. Nintendo, HAL Laboratory and Sony are
not affiliated with it. The repository does not include the game ISO.
