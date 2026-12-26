#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""GameCube PS5 Recomp Framework. Run from the project root with Python 3.11+."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from tools import compiler, demo_disc, game, pack


def workdir():
    os.chdir(game.ROOT)
    for key in ('TEMP', 'TMP', 'TMPDIR', 'ZIG_LOCAL_CACHE_DIR', 'ZIG_GLOBAL_CACHE_DIR'):
        path = game.ROOT/'.local'/key.lower()
        path.mkdir(exist_ok=True, parents=True)
        os.environ[key] = str(path)
    os.environ['PYTHONDONTWRITEBYTECODE'] = '1'
    os.environ['PYTHONUTF8'] = '1'


def doctor():
    compiler.check_runtime()
    print('gcn-recomp', compiler.REV)
    compiler.run(sys.executable, '-B', 'tools/embed_setup.py', '--check')
    cfg, zig, sdk = compiler.toolchain()
    tc = sdk.parent
    native = Path(cfg.get('vk_native', tc/'vk/native'))
    for p in [native/'app_crt.cpp', native/'app_cpp_runtime.cpp', native/'app-symbols.map',
              *[Path(cfg.get(key, tc/name)) for key, name in [
                  ('native_tool', 'ps5-native-tool.exe'), ('link_recipe', 'link-recipe.json'),
                  ('vk_unwind_script', 'vk/ps5-pie-unwind.ld'), ('vk_libc_prx', 'vk/libc.prx'),
                  ('builtins', 'libclang_rt.builtins-x86_64.a'), ('radv_local_map', 'radv-platform-local.map')]],
              compiler.GL/'lib/libSceAgc.so', compiler.GL/'lib/libSceAgcDriver.so',
              *pack.notices(transport=False).values()]:
        game.require(p.is_file(), f'Missing toolchain input {p}')
    print('Zig', compiler.run(zig, 'version', capture_output=True, text=True).stdout.strip())
    print(f'PS5 SDK and OpenGL present. SDK at {sdk}')
    for path in sorted(game.GAMES.glob('*/game.toml')):
        profile = game.load(path.parent.name)
        print(path.parent.name, profile['title_id'], profile['disc_id'], profile['name'],
              'reports:', game.report_project(profile))


def inputs(args):
    slug = args.slug
    profile = game.slug_path(slug)
    base = Path('.local/inputs')/slug
    config = base/'paths.json'
    saved = json.loads(config.read_text()) if config.exists() else {}
    iso = args.iso or (demo_disc.generate() if slug == 'pulse' else Path(saved.get('iso', base/'game.iso')))
    symbols = args.symbols or Path(saved.get('symbols', base/'symbols.txt'))
    if not args.symbols and 'symbols' not in saved and (profile/'symbols.txt').is_file():
        symbols = profile/'symbols.txt'
    tables = args.tables or Path(saved.get('tables', base/'recomp'))
    if not args.tables and 'tables' not in saved and not tables.exists():
        tables = profile/'recomp' if (profile/'recomp').is_dir() else None
    if slug=='melee' and not args.iso:
        from tools.melee_symbols import local_iso
        iso=local_iso()
    return iso, symbols, tables


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    sub.add_parser('fetch', help='Clone and verify the pinned gcn-recomp revision')
    sub.add_parser('doctor', help='Check the local PS5 toolchain, web page and profiles')
    sub.add_parser('inspect', help='Read a raw GameCube disc header and fingerprint its DOL').add_argument('iso', type=Path)
    sub.add_parser('verify', help='Check ZIP contents and checksum against the build').add_argument('slug')
    bench = sub.add_parser('bench', help='Run Melee on headless Linux with local frame statistics')
    bench.set_defaults(slug='melee',symbols=None,tables=None)
    bench.add_argument('--iso', type=Path)
    bench.add_argument('--seconds', type=int, default=30)
    bench.add_argument('--height', type=int, choices=(480,720,900,1080,1296,1440,2160), default=480)
    bench.add_argument('--snapshots', help='Optional comma-separated times in seconds')
    bench.add_argument('--input', type=Path, help='Optional controller script')
    bench.add_argument('--sample', action='store_true')
    bench.add_argument('--standard', action='store_true', help='Use the original 4:3 game camera')
    bench.add_argument('-j', '--jobs', type=int, default=min(12, os.cpu_count() or 1))
    for command, desc in [('init', 'Create a new game profile from an ISO'),
                          ('prepare', 'Validate the disc and recompile PowerPC to C'),
                          ('build', 'Recompile and package a PS5 title'),
                          ('smoke', 'Run Pulse on headless Linux with Clang and Mesa EGL')]:
        child = sub.add_parser(command, help=desc)
        if command != 'smoke':
            child.add_argument('slug')
            child.add_argument('--iso', type=Path, required=command=='init')
            child.add_argument('--symbols', type=Path, help='DTK symbols.txt')
            child.add_argument('--tables', type=Path, help='Per-game gcn-recomp steering directory')
        else:
            child.set_defaults(slug='pulse', iso=None, symbols=None, tables=None)
            child.add_argument('--capture', action='store_true', help='Save one PPM in the ignored host build folder')
        if command == 'init':
            child.add_argument('--name', required=True)
            child.add_argument('--title-id', required=True, help='Unique PPSA plus five digits')
        if command=='build':
            child.add_argument('--test-120', action='store_true', help='Melee only: benchmark with experimental geometry interpolation')
            child.add_argument('--benchmark', action='store_true', help='Include the local Melee profiling harness')
        if command in ('build', 'smoke'):
            child.add_argument('-j', '--jobs', type=int, default=min(8, os.cpu_count() or 1))

    args = parser.parse_args()
    workdir()
    if args.command == 'fetch':
        compiler.fetch()
        print('Verified', compiler.REV)
        return
    if args.command == 'doctor':
        return doctor()
    if args.command == 'inspect':
        disc = game.inspect(args.iso)
        print(json.dumps(dict(disc.identity(), entry=hex(disc.entry), files=disc.files, dol_size=len(disc.dol)), indent=2))
        return
    if args.command == 'verify':
        return pack.verify(args.slug, game.load(args.slug))
    slug = args.slug
    if args.command == 'init':
        disc = game.inspect(args.iso)
        paths = {'iso':str(args.iso.resolve())}
        for key in ('symbols', 'tables'):
            path = getattr(args, key)
            if path:
                game.require(path.is_file() if key=='symbols' else path.is_dir(), f'Invalid {key} path {path}')
                paths[key] = str(path.resolve())
        folder = game.create(slug, args.title_id, args.name, disc)
        game.write(Path('.local/inputs')/slug/'paths.json', json.dumps(paths, indent=2)+'\n')
        print(f'Created {folder}. Local paths saved under .local/inputs/{slug}/')
        print('Collector PROJECTS allowlist key:', game.report_project(game.load(slug)))
        return
    cfg = game.load(slug)
    iso, symbols, tables = inputs(args)
    disc = game.inspect(iso)
    game.check_disc(cfg, disc)
    if slug=='melee':
        from tools import melee_symbols, melee_tables
        if not args.symbols and symbols.resolve()==melee_symbols.MAP:
            symbols=melee_symbols.prepare(disc)
        if not args.tables and (not tables or tables.resolve()==melee_symbols.INPUTS/'recomp'):
            tables=melee_tables.generate(disc, symbols)
    gen = compiler.prepare(slug, cfg, disc, symbols, tables)
    if args.command == 'prepare':
        print('Generated', gen.resolve())
        return
    game.require(1<=args.jobs<=64, 'Use 1 to 64 parallel jobs')
    if args.command == 'bench':
        game.require(1<=args.seconds<=3600, 'Use 1-3600 seconds')
        exe = compiler.build(slug, cfg, gen, 'host', args.jobs)
        options = []
        if args.standard:
            options += ['--standard']
        if args.sample:
            options += ['--sample']
        if args.input:
            options += ['--input', args.input]
        if args.snapshots:
            options += ['--snapshots', args.snapshots]
        compiler.run(exe, iso, exe.parent/'data', args.seconds, args.height, *options,
                     timeout=args.seconds+35)
        return
    if args.command == 'smoke':
        exe = compiler.build(slug, cfg, gen, 'host', args.jobs)
        data = exe.parent/'data'
        data.mkdir(exist_ok=True)
        compiler.run(exe, iso, data, *([exe.parent/'frame.ppm'] if args.capture else []), timeout=35)
    else:
        compiler.run(sys.executable, '-B', 'tools/embed_setup.py', '--check')
        if args.test_120:
            game.require(slug=='melee', '--test-120 requires Melee')
        signed, libc = compiler.build(slug, cfg, gen, 'ps5', args.jobs,
                                      benchmark=args.benchmark or args.test_120, test_120=args.test_120)
        pack.publish(slug, cfg, signed, libc)


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(f'Build failed: {exc}')
