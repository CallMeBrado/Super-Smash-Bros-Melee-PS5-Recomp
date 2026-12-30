<div align="center">

<img src="https://github.com/user-attachments/assets/de53c5fb-68ee-421f-8ede-15540889df01" alt="The Super Smash Bros. Melee roster gathered under a blue sky" width="100%">

# Super Smash Bros. Melee on PS5

**A native GameCube port for PS5. Battle with up to four players on one console or play 1v1 and 2v2 online.**

![Platform](https://img.shields.io/badge/platform-PS5%20homebrew-0070D1?style=for-the-badge&logo=playstation&logoColor=white)
[![Release](https://img.shields.io/github/v/release/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp?style=for-the-badge&color=FFC933&label=release)](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/latest)
![Frame rate with interpolation](https://img.shields.io/badge/up%20to-120%20fps-7B4DFF?style=for-the-badge)
![Resolution](https://img.shields.io/badge/up%20to-4K-3EC98A?style=for-the-badge)

[![Get it on RecompStore](https://recompstore.com/assets/press/badge-dark.svg)](https://recompstore.com/game/PPSA98994)

[**Download**](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/latest) · [Features](#features) · [Install](#install) · [First launch](#first-launch) · [Play online](#play-online) · [Picture choices](#picture-choices) · [PS5 settings](#ps5-settings) · [Help](#help) · [Build it](#build-it)

</div>

---

## Features

- 🎮 **Play on the couch.** Connect up to four DualSense controllers for local VS. matches.
- 🌐 **Play online (beta).** Find a singles or doubles match, or invite friends with a six-digit room code.
- 🗳️ **Vote for the next stage.** Stay in the same room between matches and keep your fighter and team.
- 🏆 **Settle ties in Sudden Death.** Play the original 300% tiebreaker and watch the winning fighter or team celebrate.
- ⚡ **Fight in widescreen** at up to 4K, with optional frame interpolation for up to 120 fps on a 120 Hz display.
- 🔘 **Remap your controls.** Swap sticks, adjust dead zones and tune the analog triggers.
- 🎨 **Add an HD texture pack** from your phone or computer during setup or later.
- 💾 **Keep your progress.** Each registered PS5 user gets a separate save, sound preference and online record.

> [!IMPORTANT]
> **Reporting is on by default.** The port sends performance data and periodic game screenshots. The maintainer can also watch gameplay live without an on-screen indicator. [How to turn it off before first launch](#privacy)

## Screenshots

Captured on PS5. Select a picture to open the original 480 × 270 preview.

| Fountain of Dreams | Great Bay in widescreen |
| :---: | :---: |
| ![Four fighters scramble for coins on Fountain of Dreams](https://github.com/user-attachments/assets/683cc159-1afd-4766-9426-22fc58633a58) | ![A four-player fight across the dock and the swimming turtle on Great Bay](https://github.com/user-attachments/assets/720be7a8-f770-482f-af32-6edf3dfbca64) |
| **Online Sudden Death** | **Doubles victory** |
| ![Four fighters start Sudden Death at 300% on Dream Land](https://github.com/user-attachments/assets/68dd1852-821d-4e99-83e5-d50fbe4eeb2a) | ![Fox and Marth celebrate a team win](https://github.com/user-attachments/assets/21ffc1cb-05bc-4d23-8801-541b61a9091f) |

## What you need

| | |
| --- | --- |
| **PS5** | A homebrew-enabled PS5 running [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) and a registered local user for your save |
| **Game** | Your own uncompressed North American GameCube ISO of Melee, **`GALE01`, disc 1, revision 2 (1.02)** |
| **Phone or computer** | A browser on the same trusted network as the PS5 for the first upload |
| **Storage** | Space for the app, your ISO and any optional texture pack |
| **TV** | A 120 Hz display for 120 fps. The game starts with a 60 fps cap. |

<a name="install-and-play"></a>

## Install

### With RecompStore

1. Open **Games** in [RecompStore](https://github.com/elripalda/RecompStore) on your PS5.
2. Find [Super Smash Bros. Melee](https://recompstore.com/game/PPSA98994) by **CallMeBrado** and choose **Install**.
3. Open Melee from the home screen and follow [First launch](#first-launch).

### Manually

1. Download [`PPSA98994-1.0.0.zip`](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/download/v1.0.0/PPSA98994-1.0.0.zip) from the [v1.0.0 release](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/tag/v1.0.0). You can verify it with [SHA256SUMS](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/releases/download/v1.0.0/SHA256SUMS).
2. Unzip the download. Check that another app isn't already using the title ID `PPSA98994`.
3. Use FTP to copy the entire `PPSA98994` folder into `/data/homebrew/` on the PS5. Check that the executable is here.

   ```text
   /data/homebrew/PPSA98994/eboot.bin
   ```

4. Run ShadowMountPlus and open Melee from the home screen.

<a name="saves-and-updates"></a>

### Update

> [!IMPORTANT]
> Wait for saving to finish, close Melee and **keep `/data/gcf-ppsa98994/` intact**. Back up this folder before updating. It holds your ISO, settings, texture pack and player profiles.

Install the update in RecompStore or copy the new `PPSA98994` folder over the existing one in `/data/homebrew/`. To switch saves, close the game, change PS5 users and relaunch.

<details>
<summary><b>What to keep in each player's profile</b></summary>

Each registered PS5 user has a folder under `/data/gcf-ppsa98994/profiles/`.

| File | What it keeps |
| --- | --- |
| `memcard_a.raw` and `memcard_a.raw.bak` | Melee game data and the memory card backup |
| `sound-mode.bin` | Mono or Stereo, selected in Melee's **Options → Sound** menu |
| `arena.key` | Access to your online record. Keep this file private. Signing into PSN on another console won't recover it. |
| `fighter.ini` | Your last online fighter choice |

</details>

## First launch

1. **Choose your PS5 user.** Launch as the registered user who should own the save.
2. **Open the upload page.** Enter the address shown on the TV in a browser on your phone or computer, then enter the six-digit TV code.
3. **Send your game.** Choose your uncompressed `GALE01` revision 2 ISO. You can also choose one Dolphin texture ZIP with BC7 DDS or PNG files. Keep the texture pack zipped.
4. Choose **Send to PS5**. Leave the page open during verification. Melee starts automatically when the upload succeeds. Choose **Yes** when asked to create Game Data.
5. **Press Options** on the title screen. For local multiplayer, sign each extra controller into a separate PS5 user and open **VS. Mode**.

Later launches skip the upload when Melee finds a valid ISO. The first launch uses **480p at 60 fps**. To raise the resolution, see [Picture choices](#picture-choices).

<a name="online-play"></a>

## Play online

Press **Triangle** on the **Main Menu** after the title screen. Highlight **1v1** or **2v2**. Each PS5 runs the game locally and contributes one fighter. Doubles requires four consoles. Everyone should use the same build.

| Mode | How to play |
| --- | --- |
| **Quick Match** | Press Cross, pick your fighter and join a public room. |
| **Host a room** | Press Square, choose your fighter and share the six-digit code with friends. |
| **Join a room** | Highlight the same mode as the host, press Triangle and enter the code. |
| **My Stats** | Check your level, XP, wins, losses, KOs and falls without joining a match. |

Press **Square** on Zelda's portrait to switch to Sheik. In a doubles lobby, Square switches teams if the other team has room.

- **Vote.** Use the D-pad and Cross to pick one of four random stages. Once the room fills, voting ends after 12 seconds or when everyone votes. The stage with the most votes wins.
- **Fight.** Three stocks, no items and about five minutes per match. When time runs out, the side with more stocks wins. If stocks are even, the side with less damage among surviving fighters wins. An exact tie or simultaneous final KO sends the remaining fighters into Sudden Death with one stock at 300%.
- **Rematch.** After the victory animation and results, everyone returns to stage voting. Private rooms keep their codes. Press Circle in the lobby to leave. Holding Options for 1.5 seconds during a fight can forfeit the match.

> [!NOTE]
> Online play is in beta. The relay uses five frames of input delay, about 83 ms. A slow connection can stall the group. Rollback and mid-match reconnection are unavailable. [Online rules and test coverage](online/README.md)

<a name="graphics-and-texture-packs"></a>

## Picture choices

Hold **Player 1's touchpad for one second** outside Online Play. Open **Graphics**, choose a render resolution and restart Melee. The table shows combinations you can set in the Graphics tab.

| Goal | Render resolution | Display cap | Frame interpolation |
| --- | --- | --- | --- |
| **First-launch defaults** | 480p | 60 fps | Off |
| **1440p at 60 fps** | 1440p | 60 fps | Off |
| **4K at 60 fps** | 2160p | 60 fps | Off |
| **4K at up to 120 fps** | 2160p | 120 fps | On |

**Widescreen** is on by default. Fights show more of the stage on both sides. Original menus, character selection and movies keep their 4:3 framing.

**Frame interpolation** adds pictures between game updates. Inputs and physics still run at about 60 updates per second. Turning it on sets the cap to 120 fps. Restart if the display is still at 60 Hz. Leave it off to avoid the extra latency of interpolation.

Four-player tests on PS5 at 4K averaged **59.76–59.94 fps** at 60 Hz. With interpolation enabled at 120 Hz, averages ranged from **102.51 to 118.93 rendered fps**. Busy effects and shader compilation can cause dips. [See the test results](#performance-and-test-coverage).

## PS5 settings

Hold the **touchpad for one second** to open **Port settings**. Use **L1 / R1** to change tabs. Changes save automatically.

| Tab | What you can change |
| --- | --- |
| **Graphics** | Display cap, render resolution, widescreen, frame interpolation, anti-aliasing, sharpness and HD textures |
| **Picture** | Anisotropic filtering, brightness, contrast and saturation |
| **Play** | Master volume, left stick dead zone and stick sensitivity |
| **Controls** | Button mapping, stick swapping, right stick dead zone and trigger threshold |
| **System** | FPS counter, debug info, anonymous logs, notifications, texture upload and update checks |

The FPS counter includes interpolated frames and excludes repeats. **System → Debug info** separates the game and interpolation rates. **System → Updates** shows available releases and patch notes. Install updates through RecompStore or manually.

### DualSense controls

| Action | DualSense | GameCube |
| --- | --- | --- |
| Move and aim | Left stick | Control Stick |
| Smash attack in VS. Mode | Right stick | C-stick |
| Attack / confirm | Cross | A |
| Special move / back | Circle | B |
| Jump | Square / Triangle | X / Y |
| Shield and dodge | L2 / R2 | L / R |
| Grab | R1 | Z |
| Pause offline | Options | Start |
| Directional input | D-pad | D-pad |

## Help

| What you see | What to do |
| --- | --- |
| The setup page won't open | Use the full `http://` address and port on the TV. Check that both devices are on the same network. |
| The ISO is rejected | Check the region and revision. Use an uncompressed North American `GALE01` revision 2 ISO. RVZ and ZIP files won't work as discs. |
| You want to add textures later | Choose **System → Upload texture pack**, send the ZIP, enable **Graphics → HD textures** and restart. |
| Stage pictures look blurry | Melee uses the original disc thumbnails unless you [generate high-resolution stage previews](games/melee/README.md#local-stage-previews) from your own disc. |
| It stays at 60 fps | Check that your TV and PS5 output support 120 Hz, enable **Graphics → Frame interpolation** and restart. |
| Online Play is missing | Press Options on the title screen. Triangle opens Online Play only on the top-level Main Menu. |
| Your save is missing | Close the game and relaunch as the registered PS5 user who created the save. Keep your data folder when updating. |

[Controls](#dualsense-controls) · [Online guide](online/README.md) · [Reporting details](docs/reporting.md) · [Open an issue](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/issues)

<a name="reporting-and-live-view"></a>

## Privacy

- **Send anonymous logs** is on by default. The port sends performance data, your console model and system software version, a random installation ID, a session ID and periodic 480 × 270 game screenshots to `logs.callmebrado.xyz`. The installation ID stays the same across launches. The session ID changes each time. Source builds after v1.0.0 also report the stage and diagnostics for slowdowns, freezes and crashes.
- **Live View** lets the maintainer watch gameplay without an on-screen indicator, at up to 720p and 15 fps. The feed can continue for about 20 seconds after viewing stops. Screenshots are stored. The live feed keeps only the latest frame in memory. Images can show names and text drawn by the game. They exclude setup, port settings, errors, Online Play and the PS5 interface. Audio is excluded.
- **Turn sharing off.** Hold the touchpad for one second, press **L1** from Graphics and switch **System → Send anonymous logs** off. Before first launch, set `anonymous_logs = 0` in `/data/gcf-ppsa98994/port-settings.ini`. The older `game_screenshots` option no longer controls sharing. Turning reports off also stops notifications and update checks. [Reporting details](docs/reporting.md)
- **Online Play** works with reports off. Other players see your local PS5 user name, fighter, level and record. The relay at `melee.callmebrado.xyz` saves results using a separate credential for each profile. [Online play and data](online/README.md#records-and-identity)

<a name="build-from-source"></a>

## Build it

You only need this section to build Melee from source. To build the published version, use the [v1.0.0 source](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/tree/v1.0.0).

On Windows, follow the [toolchain setup](docs/setup.md) to install the
dependencies and configure `.local/guest.json`. Place your own uncompressed
ISO in the repository root. Run these commands in PowerShell.

```powershell
python -B build.py fetch
python -B build.py doctor
python -B build.py build melee -j 12
python -B build.py verify melee
```

The build creates `dist/PPSA98994-01.000.000.zip` with a SHA-256 checksum.
The unpacked title is under `build/melee/setup/PPSA98994/`.

<details>
<summary><b>What's in this repository</b></summary>

| Path | What it contains |
| --- | --- |
| [`games/melee/`](games/melee/) | Game profile, widescreen camera, frame interpolation and online match transitions |
| [`src/`](src/) | First-launch uploader, port settings, online menus, texture packs and reporting |
| [`guest/`](guest/) | Renderer, input mapping, save handling and game integration |
| [`platform/`](platform/) | PS5 display, audio, controllers and title metadata |
| [`online/`](online/) | Matchmaking, input relay, player records and Docker deployment |
| [`tools/`](tools/) | Recompiler setup, builds, packaging and stage preview generation |
| [`tests/`](tests/) | Checks for game behavior, uploads, rendering, profiles and multiplayer |
| [`docs/`](docs/) | Framework, toolchain, reporting and licensing notes |

</details>

<details>
<summary><b>Toolchain setup, rebuild and verification</b></summary>

Use `--iso` on the build command to select a specific file. The first build
verifies the disc and [pinned Melee function map](https://github.com/doldecomp/melee/tree/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/config/GALE01),
then derives the scheduler hints from the executable. Later builds reuse
the map in `.local/inputs/melee/`. The generator reports one external branch
in `__OSDBJump`, a debug vector.

[Local artwork](docs/porting.md#2-supply-analysis-and-generate-c) is optional. Without it, a fresh checkout uses the framework icon and omits the custom launch splash.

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

<a name="performance-and-test-coverage"></a>

<details>
<summary><b>Earlier development measurements and installation checks</b></summary>

### Installation and online tests

On one PS5, a clean install opened the browser uploader. A manual replacement of the full app folder kept the ISO and the test player's memory card intact. The same saved name appeared after the update. This checked two different executables with the same version number. RecompStore's version detection was outside that test.

Online tests used one PS5 and up to three independent clients on a computer. They covered singles, doubles, Sudden Death, victory animations, rematches and returning to stage voting. Four physical PS5 consoles and long sessions over distant networks still need testing.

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

## Credits

- **HAL Laboratory** developed the original GameCube game, published by **Nintendo**.
- **CallMeBrado** built the PS5 port using the [GameCube PS5 Recomp Framework](docs/framework.md) at revision `1126ab9`.
- **Ethan Nicholas** developed [gcn-recomp](https://github.com/ethannicholas/gcn-recomp), the translator and runtime.
- The [doldecomp Melee project](https://github.com/doldecomp/melee) provided the function map.
- [PS5 Payload SDK](https://github.com/mihawk-99/PS5_PayloadSDK), [PS5 Vulkan](https://github.com/mihawk-99/PS5_Vulkan) and [PS5 OpenGL](https://github.com/JMUtechnologies/ps5-opengl) provide the platform tools and graphics support.

**Support the port** · [Buy Me a Coffee](https://buymeacoffee.com/callmebrado) · [Ko-fi](https://ko-fi.com/callmebrado)

<a name="credits-and-license"></a>

## License

The port's own code is under [GPL-3.0-or-later](LICENSE). See the [GameCube runtime's MIT license](docs/GCN-LICENSE.txt) and [third-party notices](docs/setup.md#notices). The release ZIP includes a `licenses/` folder.

## Legal

This is an unofficial fan project. Nintendo, HAL Laboratory and Sony have no affiliation with it and do not endorse it. The original disc image is not included. Names, trademarks and artwork belong to their respective owners. Rights holders can [contact the maintainer](https://github.com/CallMeBrado/Super-Smash-Bros-Melee-PS5-Recomp/issues).
