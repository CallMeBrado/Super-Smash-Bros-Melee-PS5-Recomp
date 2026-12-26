# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the public CLI with an isolated second title and no native adapters."""
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile
import zipfile
from profile_test import ROOT, second_disc


def cli(*args, fail=False):
    result = subprocess.run([sys.executable, '-B', 'build.py', *args], text=True,
                            capture_output=True)
    if fail != bool(result.returncode):
        raise RuntimeError(result.stdout+result.stderr)
    if not fail:
        print(result.stdout.rstrip())
    return result.stdout+result.stderr


def main():
    os.chdir(ROOT)
    (ROOT/'build').mkdir(exist_ok=True)
    slug = 'test-'+secrets.token_hex(6)
    title = 'PPSA98992'
    folders = [ROOT/p/slug for p in ('games', '.local/inputs', 'build')]
    archive = ROOT/'dist'/f'{title}-01.000.000.zip'
    files = [archive, archive.with_suffix('.zip.sha256'), archive.with_suffix('.zip.part')]
    if any(path.exists() or path.is_symlink() for path in folders+files):
        raise RuntimeError('Second-title test outputs are already in use')
    with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
        image, symbols = Path(tmp)/'test disc.iso', Path(tmp)/'symbols.txt'
        data = second_disc()
        image.write_bytes(data)
        symbols.write_text('step = .text:0x80006000; // type:function size:0xC scope:global\n')
        try:
            cli('init', slug, '--title-id', title, '--name', 'Second Test',
                '--iso', image, '--symbols', symbols)
            data[7] ^= 1
            image.write_bytes(data)
            assert 'revision' in cli('prepare', slug, fail=True)
            image.write_bytes(second_disc())
            wrong = Path(tmp)/'wrong.txt'
            wrong.write_text('step = .text:0x80004000; // type:function size:0xC scope:global\n')
            assert 'must include entry' in cli('prepare', slug, '--symbols', wrong, fail=True)
            cli('build', slug)
            cli('verify', slug)
            with zipfile.ZipFile(archive) as z:
                meta = json.loads(z.read(f'{title}/sce_sys/param.json'))
                assert meta['titleId']==title and meta['localizedParameters']['en-US']['titleName']=='Second Test'
                assert all(f.startswith(title+'/') and not f.endswith(('.iso','.dol','.raw')) for f in z.namelist())
            assert 'GCFX02' in (folders[-1]/'gen/game_config.h').read_text()
            assert 'fn_80006000' in (folders[-1]/'gen/recomp_funcs.h').read_text()
            with archive.open('ab') as f:
                f.write(b'bad')
            assert 'checksum mismatch' in cli('verify', slug, fail=True)
            print('Second title, revision guard and ZIP tamper detection passed')
        finally:
            for p in files:
                p.unlink(missing_ok=True)
            for p in folders:
                if p.exists() and p.resolve().parent == p.parent.resolve() and p.name == slug:
                    shutil.rmtree(p)


if __name__ == '__main__':
    main()
