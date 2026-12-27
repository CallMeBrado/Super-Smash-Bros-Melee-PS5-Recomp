# Framework reference

Build a PS5 homebrew title from a GameCube executable, a matching function map and title-specific adapters. Each port gets its own profile, generated code, PS5 title ID and save directory. The renderer, setup page and controller menu live in one shared implementation.

**Start with Pulse.** The included example creates its own 16 KiB test disc. Three PowerPC instructions advance a counter, and a native adapter uses that counter to animate a crystal and three orbiting lights. It exercises the real recompiler, dispatch table, guest clock and graphics pipeline. No commercial files are needed.

## First build

Use PowerShell from the repository root. For a fresh clone, follow [toolchain setup](setup.md) first.

```powershell
python -B build.py doctor
python -B build.py build pulse
python -B build.py verify pulse
```

| Output | Purpose |
| --- | --- |
| `dist/PPSA98991-01.000.000.zip` | PS5 homebrew folder archive with the executable, runtime library, icon, title metadata and notices |
| `dist/PPSA98991-01.000.000.zip.sha256` | Checksum of the ZIP |
| `build/pulse/setup/PPSA98991/` | Unpacked title folder |
| `build/pulse/pulse.iso` | Original demo image to select on first launch |

The build runs locally and never contacts your console. Before installing Pulse on a homebrew-capable PS5, check that its example ID `PPSA98991` is unused. On first launch, open the address shown on the TV from a trusted device on the same LAN, enter the six-digit code and select `pulse.iso`. The upload server stops when setup finishes. Future launches skip setup when the disc matches.

New PS5 installations send periodic performance reports, game screenshots and, while the maintainer is watching, live pictures to [Player Logs](reporting.md). In **System**, switch off **Send anonymous logs** to stop all of it. That also turns off the update check and messages from the maintainer.

Hold the touchpad for one second to open settings. Use L1/R1 to change tabs, the D-pad to navigate, Cross to select and Circle to close.

## Start a port

```powershell
python -B build.py inspect ".local/inputs/my-game/game.iso"
python -B build.py init my-game --name "My Game" --title-id PPSA98993 --iso ".local/inputs/my-game/game.iso" --symbols ".local/inputs/my-game/symbols.txt"
python -B build.py prepare my-game
python -B build.py build my-game
```

Use a unique ID and a symbol map made for that exact disc revision. You can omit `--symbols` at initialization and supply the file later. See [adding a title](porting.md) for the folder layout, hook example, first-boot checklist and limitations.

## Shared features

| Component | What a new port inherits |
| --- | --- |
| Build | Pinned PowerPC-to-C recompiler, separate object caches, incremental compilation, PS5 linker, executable inspection and ZIP verification |
| Setup | LAN upload with one-time code, disc ID and revision checks, executable SHA-256 and filesystem bounds checks |
| Graphics | GX through OpenGL, shader caching, 4:3 presentation, render heights from 480p to 2160p, anti-aliasing, sharpening and anisotropic filtering |
| Input and audio | Up to four local DualSense inputs, remapping, stick and trigger adjustments, PS5 AudioOut |
| Storage | Per-title settings and per-user memory card with a backup on successful reopen |
| Textures | Optional Dolphin-style ZIPs with supported PNG and DDS textures, background decoding and incremental uploads |
| Diagnostics | Local FPS counter and debug overlay with guest frames, retrace rate, output rate, audio and connected pads |
| [Player Logs](reporting.md) | Verified HTTPS reports, game-only screenshots and Live View under one switch, console model and firmware, a stable installation ID per title, a new session for each launch and delivery status |
| [Notifications and updates](reporting.md#notifications-and-updates) | On-screen messages from the dashboard with their own switch, and an **Updates** page with the newest release and its notes |

The default is 480p with a 60 Hz display cap. A 120 Hz output cap does **not** create extra simulation steps or interpolated frames. True widescreen, frame interpolation, game-specific prompts, online play and compatibility fixes require work in the individual port. Live View is excluded.

## Validation

- `python -B tests/profile_test.py` checks two synthetic disc layouts and invalid inputs on Windows or Linux.
- `python -B tests/second_title.py` builds a temporary second PS5 title from a different disc ID, revision and entry point. It checks rejection of mismatched inputs and a modified ZIP.
- `sh tests/check.sh` runs the Linux/WSL suite. It exercises browser setup, Pulse frame readback, controller mapping, memory card persistence, reporting through a mock collector and render output at 480p, 1440p and 2160p.

Host rendering tests and executable integrity checks do not measure PS5 hardware performance.

## Source and credits

Framework code is licensed under [GPL-3.0-or-later](../LICENSE). The PS5 services adapt work from CallMeBrado's Double Dash and [Pokopia](https://github.com/CallMeBrado/Pokopia-PS5-Recomp/tree/bd1a2b5bbf982e08d6c2a446ea25989efb3f545b) ports. The pinned [gcn-recomp](https://github.com/ethannicholas/gcn-recomp/tree/8f55f2fc91d0d68ef7e25e3264a9fa2eeafe43a8) runtime is [MIT licensed](GCN-LICENSE.txt). See [toolchain setup](setup.md) for additional credits. Keep local toolchains, generated guest code, game data, credentials, captures and release binaries out of Git.
