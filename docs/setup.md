# Toolchain setup

Use one checkout per workspace. All commands below run from its root. Python 3.11 or later and Git are required. Build tools, SDK files and generated code stay under ignored directories.

## Fetch the PowerPC tools

```powershell
python -B build.py fetch
python -B build.py prepare pulse
```

`fetch` clones [gcn-recomp](https://github.com/ethannicholas/gcn-recomp) at `8f55f2fc91d0d68ef7e25e3264a9fa2eeafe43a8` under `.local/gcn-recomp`. An existing checkout is verified and left intact. Keep the checkout clean. The build applies source adaptations under `build/<slug>/`, so you can inspect the original and adapted files separately.

`prepare` generates the demo ISO, validates it, extracts its DOL and generates C. This step requires no PS5 tools.

## Windows PS5 build

The tested configuration uses the **Pokopia PS5 Builder toolchain v1** and Zig 0.17.0. If you already have that builder, copy only the tool directories into this checkout. No other port's source, game, settings or logs are needed.

| Path | Contents |
| --- | --- |
| `.local/zig/` | `zig.exe` with its matching `lib/` |
| `.local/toolchain/sdk/target/` | Homebrew C/C++ headers, libraries and stubs, including `lib/libc.a` with `_setjmp.o` |
| `.local/toolchain/vk/` | `native/`, `libc.prx` and `ps5-pie-unwind.ld` |
| `.local/toolchain/` | `ps5-native-tool.exe`, `link-recipe.json`, `radv-platform-local.map` and `libclang_rt.builtins-x86_64.a` |

The original builder records its component versions in `SOURCES.txt`. The tested SDK is [PS5_PayloadSDK b83202b](https://github.com/mihawk-99/PS5_PayloadSDK/tree/b83202be73e930050e00de0f1b4d9ec46c0391bf). Native tooling and the clean-room libc come from [PS5_Vulkan 7f492b4](https://github.com/mihawk-99/PS5_Vulkan/tree/7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc).

On a new checkout, copy the example configuration once. The driver build needs Python packages Mako and PyYAML, tar, GNU patch and GitHub CLI. Git for Windows includes patch. The installer can also use the [OpenGL 1.0.2 release](https://github.com/JMUtechnologies/ps5-opengl/releases/tag/v1.0.2) archive placed directly at `.local/opengl/ps5-opengl-sdk-1.0.2.tar.gz`. It checks the pinned SHA-256 before extracting.

```powershell
Copy-Item examples/guest.json .local/guest.json
python -B tools/opengl.py
python -B build.py doctor
python -B build.py build pulse
python -B build.py verify pulse
```

The first PS5 build and the full Linux checks fetch [Mbed TLS 3.6.8](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8) and the [Mozilla CA snapshot](https://curl.se/ca/cacert-2026-12-03.pem). Both checksums are pinned. For an offline build, stage these as `.local/mbedtls-3.6.8.tar.bz2` and `.local/cacert-2026-12-03.pem`. Use Python 3.11.4+ for the archive extraction filter.

Rerun `tools/opengl.py` when its driver patches change. Use `-j 4` on the build command to limit parallel compiler jobs. After replacing a compiler or SDK in place, start with a fresh build directory for the affected title.

## Linux or WSL checks

Use a C++20-capable Clang toolchain, GNU ar, OpenSSL 3 CLI, zlib, EGL development files, a Mesa driver such as llvmpipe, Git and Python 3.11+. The tests use surfaceless EGL and loopback sockets. No console, display server or PS5 SDK is needed.

```sh
python3 -B build.py fetch
sh tests/check.sh
```

For a short rerun using system EGL, run `python3 -B build.py smoke --capture`. When using a locally staged Mesa tree at `.local/egl-host/usr`, source `. tests/egl.sh` first. The capture goes to `build/pulse/host/frame.ppm`. This test checks three distinct color frames. It provides no timing guarantee.

## Notices

The third-party files retain their own notices, including [DejaVu Sans](../src/ui/osk_font.h), [stb_image](../src/third_party/stb_image.h) and [bcdec](../src/third_party/bcdec.h). The PS5 ZIP includes the framework and runtime license texts and the OpenGL SDK notices, Mbed TLS license and [CA bundle notice](ca-bundle.txt). Review component licenses and source distribution obligations before sharing a title.
