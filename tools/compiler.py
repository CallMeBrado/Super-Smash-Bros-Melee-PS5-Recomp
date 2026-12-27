# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile a title, its adapters and the pinned runtime for PS5 or headless Linux."""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
import sys

from tools import game, gl_patch, texture_patch

GCN = Path('.local/gcn-recomp')
RT = GCN/'runtime'
GL = Path('.local/opengl/sdk')
REV = '8f55f2fc91d0d68ef7e25e3264a9fa2eeafe43a8'
REPO = 'https://github.com/ethannicholas/gcn-recomp.git'


def run(*args, **kwargs):
    return subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def check_runtime():
    game.require((GCN/'.git').exists(), 'Run python build.py fetch first')
    def git(*args):
        return run('git', '-C', GCN, *args, capture_output=True, text=True).stdout.strip()
    game.require(git('rev-parse', 'HEAD') == REV and not git('status', '--porcelain'),
                 f'{GCN} must be a clean checkout of {REV}')


def fetch():
    if not GCN.exists():
        run('git', 'clone', '--no-checkout', REPO, GCN)
        run('git', '-C', GCN, 'checkout', '--detach', REV)
    check_runtime()


def prepare(slug, cfg, disc, symbols, tables):
    game.check_disc(cfg, disc)
    check_runtime()
    root = Path('build')/slug
    gen = root/'gen'
    game.require(symbols.is_file(), f'Missing function map {symbols}. Supply --symbols or see README.md')
    # Check the DTK map before invoking the generator. A wrong map may
    # otherwise yield an empty dispatch table or an out-of-range DOL read.
    entry = re.compile(r'^\S+ = \.\w+:0x([a-fA-F0-9]+); // (.*)$')
    functions = set()
    for line in symbols.read_text(encoding='utf-8-sig').splitlines():
        match = entry.match(line.strip())
        if not match:
            continue
        attrs = dict(token.split(':', 1) for token in match[2].split() if ':' in token)
        if attrs.get('type') == 'function' and int(attrs.get('size', '0'), 16):
            addr = int(match[1], 16)
            game.require(addr not in functions, f'Duplicate function at 0x{addr:08X}')
            functions.add(addr)
    game.require(cfg['entry'] in functions, f"DTK map must include entry 0x{cfg['entry']:08X} with a size")
    if not tables:
        tables = root/'empty-tables'
        tables.mkdir(parents=True, exist_ok=True)
    game.require(tables.is_dir(), f'Missing analysis directory {tables}')
    game.write(gen/'game_config.h', game.header(cfg))
    for ext in ('syms', 'modules', 'rels', 'relocs'):
        game.require(not (root/f'main.dol.{ext}').exists(), f'Unexpected main.dol.{ext} sidecar')
    game.write(root/'main.dol', disc.dol)
    run(sys.executable, '-B', GCN/'recomp/recomp.py', root/'main.dol', symbols, gen, tables)
    declarations = (gen/'recomp_funcs.h').read_text(encoding='utf-8')
    for addr in [cfg['entry'], *cfg.get('wrap', [])]:
        game.require(f'void fn_{addr:08X}(' in declarations, f'Missing function at 0x{addr:08X} in symbol map')
    return gen


def card_device(out):
    # Replace only the storage layer. EXI commands are handled by the pinned runtime.
    source = (RT/'hw/memcard.cpp').read_text(encoding='utf-8')
    for start, end in [('MemCard::MemCard(', 'static void put16('),
                       ('void MemCard::flush()', 'void MemCard::select()')]:
        a = source.index(start)
        source = source[:a] + source[source.index(end, a):]
    source = source.replace('#include "../', '#include "').replace(
        '#include "memcard.h"', '#include "hw/memcard.h"')
    path = out/'memcard.cpp'
    game.write(path, source)
    return path


def toolchain():
    opts = json.loads(Path('.local/guest.json').read_text(encoding='utf-8-sig'))
    zig, sdk = (Path(opts[k]).resolve() for k in ('zig', 'sdk'))
    game.require(zig.is_file() and (sdk/'target/lib').is_dir(), 'Check .local/guest.json toolchain paths')
    game.require((GL/'lib/libPS5OpenGL.a').is_file(), 'Run python tools/opengl.py first')
    return opts, zig, sdk


def build(slug, cfg, gen, target, jobs, *, benchmark=False, test_120=False):
    ps5 = target == 'ps5'
    adapter = Path('games')/slug/'src'
    out = gen.parent/target
    objdir = out/'obj'
    objdir.mkdir(parents=True, exist_ok=True)
    gl = out/'opengl'
    keys = Path('.local/inputs')/slug/'shader_keys.bin'
    gl_patch.generate(gl/'gx_gl.cpp', gl/'shader_keys.h', keys if keys.is_file() else None)
    texture = out/'gx/texture.cpp'
    texture_patch.generate(texture)
    flags = ['-O2', '-ffunction-sections', '-fdata-sections', '-fno-strict-aliasing',
             '-fwrapv', '-ffp-contract=off', '-Wno-parentheses-equality', '-Wno-unused-label',
             f'-DGCN_DISC_ID="{cfg["disc_id"]}"', '-DGCF_OPENGL', '-DGCF_GUEST', '-DNDEBUG',
             '-I'+str(gen), '-I'+str(RT), '-Isrc', '-Iplatform', '-Iguest', '-I'+str(RT/'gx'),
             '-I'+str(RT/'gx/glad/include'), '-I'+str(gl), '-I'+str(adapter)]
    skip = {'main', 'bench_main', 'input_map', 'input_defaults', 'input_script',
            'ffb', 'audio_stub', 'audio_sdl', 'png', 'record', 'render_gl', 'gl_load',
            'shadergen', 'telemetry', 'vr_config', 'host_profile', 'render_stub'}
    shell = [*sorted(Path('src').glob('*.c')), Path('platform/gl_display.c')]
    if ps5:
        from tools import secure_transport, trust_roots
        opts, zig, sdk = toolchain()
        tls = secure_transport.build('ps5', jobs=jobs)
        roots = trust_roots.prepare()
        native = Path(opts.get('vk_native', sdk.parent/'vk/native'))
        cc = [zig, 'clang', '-resource-dir', zig.parent/'lib', '-target', 'x86_64-sie-ps5',
              '-fvisibility-nodllstorageclass=default', '-isysroot', sdk,
              '-isystem', sdk/'target/include/c++/v1', '-isystem', sdk/'target/include',
              '-fno-stack-protector', '-fno-plt', '-femulated-tls', '-fdenormal-fp-math=ieee',
              '-march=znver2', '-fPIC', '-funwind-tables']
        flags += ['-D__ORBIS__', '-D__PROSPERO__', '-D_BSD_SOURCE=1', '-D_XOPEN_SOURCE=700',
                  '-DEGL_NO_PLATFORM_SPECIFIC_TYPES',
                  '-I'+str(GL/'include')]
        ar = [zig, 'ar']
        skip.add('platform')
        shell.extend([native/'app_crt.cpp', native/'app_cpp_runtime.cpp',
                      Path('platform/ps5.c'), Path('platform/gl_shims.c')])
    else:
        cc, ar = ['clang'], ['ar']
        shell.append(Path('tests/melee_host.cpp' if slug=='melee' else 'tests/host.cpp'))
    generated = re.findall(r'\$\{RECOMP_GEN_DIR\}/(recomp_\w+\.c)', (gen/'sources.cmake').read_text())
    game.require('recomp_table.c' in generated, 'Missing dispatch table')
    if slug == 'melee':
        from tools import melee_card
        card = melee_card.generate(RT, out)
    else:
        card = card_device(out)
    overrides = {RT/'hw/memcard.cpp': card, RT/'gx/texture.cpp': texture}
    if slug == 'melee':
        overrides[RT/'hw/exi.cpp'] = melee_card.generate_exi(RT, out)
    units = [gen/s for s in generated]
    if slug == 'melee':
        from tools import melee_jumps
        units = melee_jumps.bind(units, out)
    units += [overrides.get(p,p) for p in sorted(RT.rglob('*.cpp')) if p.stem not in skip]
    units += [*sorted(Path('guest').glob('*.cpp')), gl/'gx_gl.cpp', RT/'gx/shadergen.cpp',
              RT/'gx/glad/src/gl.c', Path('platform/gcn_sound.cpp')]
    if ps5:
        units.append(Path('platform/gcn_system.cpp'))
    shell += [s for s in sorted(adapter.rglob('*')) if s.suffix in ('.cpp','.c')]
    headers = [p for d in (gen, RT, Path('src'), Path('guest'), Path('platform'), adapter, gl)
               for p in d.rglob('*') if p.suffix in ('.h', '.hpp', '.inc')]
    stamp = max(p.stat().st_mtime_ns for p in headers)
    # The generated PowerPC sources only include recomp_funcs.h and the
    # pinned CPU headers. Reuse them when adjusting the shell or the GX backend.
    guest_stamp = max(p.stat().st_mtime_ns for p in headers if p.is_relative_to(RT) or p.name=='recomp_funcs.h')
    if ps5:
        tls_stamp = max(p.stat().st_mtime_ns for p in (tls, roots/'gcf_roots.h', Path('tools/tls/gcf_tls.h')))
    avx = ps5 or (Path('/proc/cpuinfo').exists() and 'avx2' in Path('/proc/cpuinfo').read_text().split())

    def compile_one(p):
        lang = ['-std=c++20', '-fno-exceptions', '-fno-rtti'] if p.suffix == '.cpp' else ['-std=gnu11']
        cmd = [*cc, *flags, *lang]
        changed = max(guest_stamp if p.parent == gen else stamp, p.stat().st_mtime_ns)
        if slug=='melee' and p==texture:
            cmd.append('-DMELEE_STAGE_HD')
        if ps5 and slug=='melee' and p in (Path('platform/ps5.c'), Path('guest/bridge.cpp'), adapter/'arena.cpp',
                                           Path('src/arena_client.c'),Path('src/arena_art.c'),Path('src/https_post.c'),Path('src/app.c'),Path('src/ui.c')):
            cmd += ['-DMELEE_ONLINE']
        if ps5 and p in (Path('src/https_post.c'), Path('src/reports.c')):
            cmd += ['-DGCF_HTTPS', '-I'+str(roots), *secure_transport.flags()]
            changed = max(changed, tls_stamp)
        if slug=='melee' and p in (Path('guest/bridge.cpp'), Path('src/ui.c')):
            cmd.append('-DMELEE_WIDESCREEN')
        if slug=='melee' and p==Path('guest/bridge.cpp'):
            cmd.append('-DMELEE_REALTIME')
        if ps5 and slug=='melee' and p in (Path('platform/ps5.c'),Path('platform/gcn_system.cpp'),Path('src/arena_client.c'),adapter/'scene.cpp',adapter/'arena.cpp') and benchmark:
            cmd.append('-DMELEE_BENCH')
        if ps5 and slug=='melee' and p in (Path('guest/bridge.cpp'), gl/'gx_gl.cpp', Path('src/ui.c')):
            cmd.append('-DMELEE_INTERPOLATION')
        if test_120 and p==Path('src/ui.c'):
            cmd.append('-DMELEE_TEST_DEFAULT')
        if ps5 and p.parent in (gen,out/'jumps'):
            cmd.append('-Wno-unreachable-code-generic-assoc')
        if p.name == 'raster.cpp' and avx:
            cmd.append('-mavx2')
        suffix = sha256(p.as_posix().encode()).hexdigest()[:12]
        obj = objdir/f'{p.stem}-{suffix}.o'
        key = obj.with_suffix('.args')
        signature = repr(cmd)
        if (obj.exists() and obj.stat().st_mtime_ns >= changed
                and key.is_file() and key.read_text() == signature):
            return obj
        tmp = obj.with_suffix('.part')
        run(*cmd, '-c', p, '-o', tmp)
        tmp.replace(obj)
        game.write(key, signature)
        return obj

    print(f'{target}: {len(units)} runtime and {len(shell)} shell/adapter sources', flush=True)
    with ThreadPoolExecutor(jobs) as pool:
        objects = list(pool.map(compile_one, units))
        inputs = list(pool.map(compile_one, shell))
    archive = out/'guest.a'
    tmp = out/'guest.tmp.a'
    tmp.unlink(missing_ok=True)
    # Bound each invocation for Windows with large generated titles.
    for start in range(0, len(objects), 180):
        run(*ar, 'rcs', tmp, *objects[start:start+180])
    tmp.replace(archive)
    wraps = [f'--wrap=fn_{addr:08X}' for addr in cfg.get('wrap', [])]
    if ps5:
        if slug=='melee':
            wraps.extend('--wrap=fn_'+a for a in ('800198E0','8001CDB4','801A55EC','8016E934','801B15C8','8016EBC0','801B1688','801B16C8','8015D00C'))
        if benchmark and slug=='melee':
            wraps.extend(['--wrap=fn_8033DB4C','--wrap=fn_80380580'])
        from tools import ps5 as native_link
        return native_link.link(out, cfg, opts, zig, sdk, inputs, archive, wraps, tls)
    exe = out/'smoke'
    run('clang++', '-pthread', '-Wl,--gc-sections', *['-Wl,'+s for s in wraps], *inputs,
        archive, '-lEGL', '-o', exe)
    return exe
