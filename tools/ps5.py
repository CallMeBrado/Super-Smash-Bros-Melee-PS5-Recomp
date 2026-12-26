# SPDX-License-Identifier: GPL-3.0-or-later
"""PS5 homebrew linker adapted from CallMeBrado's Pokopia and Double Dash builds."""
import json
from pathlib import Path
import struct
from tools.compiler import GL, run
from tools.game import require


def check_image(path):
    """Keep large state on the title heap."""
    with path.open("rb") as elf:
        header = elf.read(64)
        if header[:6] != b"\x7fELF\x02\x01" or len(header) != 64:
            raise ValueError(f"Not a little-endian ELF64 image: {path}")
        off = struct.unpack_from("<Q", header, 32)[0]
        stride, count = struct.unpack_from("<HH", header, 54)
        if stride != 56 or count == 0:
            raise ValueError("Unexpected program header layout")
        elf.seek(off)
        zero_fill, loads = 0, 0
        for _ in range(count):
            kind, flags, offset, va, pa, file_size, mem_size, align = struct.unpack(
                "<II6Q", elf.read(stride))
            if kind == 1:
                if mem_size < file_size:
                    raise ValueError("Invalid loadable segment")
                zero_fill += mem_size - file_size
                loads += 1
        if not loads or zero_fill > 32 * 1024 * 1024:
            raise ValueError(f"Unsafe launch image: {loads} load segments, "
                             f"{zero_fill:,} zero-fill bytes (32 MiB limit)")
        print(f"{path.name}: {loads} load segments, {zero_fill:,} zero-fill bytes", flush=True)


def link(out, profile, cfg, zig, sdk, objects, guest, hooks, tls):
    tc = sdk.parent
    native = Path(cfg.get("vk_native", tc / "vk/native"))
    tool = Path(cfg.get("native_tool", tc / "ps5-native-tool.exe"))
    recipe = json.loads(Path(cfg.get("link_recipe", tc / "link-recipe.json")).read_text())
    lib = sdk / "target/lib"
    # The GCN scheduler uses mask-free _setjmp/_longjmp for cooperative
    # context switches. Keep the buffer layout and implementation together
    # by taking exactly that object from the matching homebrew SDK.
    context = out / "_setjmp.o"
    data = run(zig, "ar", "p", lib/"libc.a", "_setjmp.o", capture_output=True).stdout
    require(data.startswith(b"\x7fELF"), "SDK libc.a is missing _setjmp.o")
    context.write_bytes(data)
    gl = GL
    driver = ["-u", "ps5_agc_gate2_run", "-L", gl/"lib", gl/"lib/libPS5OpenGL.a"]
    stubs = [gl/"lib/libSceAgc.so", gl/"lib/libSceAgcDriver.so"]
    stub_args = [arg for stub in stubs for arg in ("--stub",stub)]
    wraps = [flag for flag in recipe["flags"] if flag.startswith(("--wrap=", "--defsym="))]
    wraps += ["--wrap=mkstemp", "--wrap=isatty", "--wrap=localeconv", *hooks]
    linked = out / (profile["title_id"] + ".elf")
    converted = out / "eboot.elf"
    args = ["-m", "elf_x86_64", "-pie", "--gc-sections", "--eh-frame-hdr", "-z", "max-page-size=0x4000",
            "-mllvm", "-emulated-tls", "-T", cfg.get("vk_unwind_script", tc / "vk/ps5-pie-unwind.ld"),
            "-L", native, "-L", lib, *wraps, "--version-script", cfg.get("radv_local_map", tc / "radv-platform-local.map"),
            "--version-script", native / "app-symbols.map", "--exclude-libs=ALL",
            "-e", "_start", "-o", linked, *objects, context, "--start-group",
            guest, tls, *driver, lib / "libc++.a", lib / "libc++abi.a", lib / "libunwind.a",
            cfg.get("builtins", tc / "libclang_rt.builtins-x86_64.a"), lib / "libps5platform.a",
            "--end-group", *stubs, "--as-needed", *sorted(lib.glob("*.so")), "--hash-style=gnu"]
    rsp = out / "link.rsp"
    rsp.write_text("\n".join('"' + str(x).replace("\\", "/") + '"' for x in args), encoding="utf-8")
    run(zig, "ld.lld", f"@{rsp}")
    check_image(linked)
    run(tool, "link", "--in", linked, "--out", converted, "--stub-dir", lib, *stub_args,
        "--module-sdk", "0x02000009", "--companion-sdk", "0x08050001", "--file-name", "eboot.elf")
    check_image(converted)
    signed = out / "eboot.bin"
    run(tool, "self", "--sign", "--in", converted, "--out", signed, "--magic", "0x1D3D154F")
    result = run(tool, "self", "--inspect", "--file", signed, capture_output=True, text=True)
    report = result.stdout + result.stderr
    print(report.strip())
    require("integrity: valid" in report.lower(), "PS5 native tool did not confirm SELF integrity")
    return signed, Path(cfg.get("vk_libc_prx", tc / "vk/libc.prx"))
