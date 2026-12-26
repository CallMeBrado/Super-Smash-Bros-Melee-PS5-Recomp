# SPDX-License-Identifier: GPL-3.0-or-later
"""Fetch and verify the GALE01 revision 2 function map for the local disc."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import urllib.request

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools import game

# doldecomp/melee's config/GALE01/build.sha1 identifies this same DOL as
# 08e0bf20134dfcb260699671004527b2d6bb1a45. Only download the analysis map.
REV = '80d9ed0001f2223d4f6efd61be093d1d489cd5fd'
URL = f'https://raw.githubusercontent.com/doldecomp/melee/{REV}/config/GALE01/symbols.txt'
MAP_SHA256 = '64b3feb15a03b747c532783978e527cf3664854a822d3a5b10f6139c4acec089'
DOL_SHA256 = 'dc21504513424350bda17a7c65e82371b45112a5dfc1e9f2749a8b7ab0eff646'
INPUTS = game.ROOT/'.local/inputs/melee'
MAP = INPUTS/'symbols.txt'
FUNCTIONS = 19827


def verify_map(data, disc):
    game.require(hashlib.sha256(data).hexdigest() == MAP_SHA256,
                 'Unexpected symbols.txt checksum. Move any edited map aside and retry.')
    starts = struct.unpack_from('>7I', disc.dol, 0x48)
    sizes = struct.unpack_from('>7I', disc.dol, 0x90)
    code = [(a, a+n) for a, n in zip(starts, sizes) if n]
    functions = {}
    last_end = 0
    for match in re.finditer(rb'^(\S+) = \.(?:init|text):0x([0-9A-Fa-f]+); // '
                             rb'type:function size:0x([0-9A-Fa-f]+)\b', data, re.M):
        name, addr, size = match.groups()
        start, length = int(addr, 16), int(size, 16)
        end = start + length
        game.require(start >= last_end and length and not ((start | length) & 3)
                     and any(lo <= start and end <= hi for lo, hi in code),
                     f'Invalid or overlapping code range at 0x{start:08X}')
        functions[start] = name
        last_end = end
    game.require(len(functions) == FUNCTIONS and functions.get(disc.entry) == b'__start',
                 'Incomplete function map or wrong entry point')


def prepare(disc, *, offline=False):
    """Return the validated DTK map. Reuse the local copy when available."""
    game.require((disc.disc_id, disc.disc_number, disc.revision, disc.dol_sha256)
                 == ('GALE01', 0, 2, DOL_SHA256), 'Expected GALE01 revision 2 and its original DOL')
    if MAP.exists():
        verify_map(MAP.read_bytes(), disc)
    else:
        game.require(not offline, f'Missing cached map {MAP}')
        with urllib.request.urlopen(URL, timeout=45) as source:
            data = source.read(4 * 1024 * 1024)
        verify_map(data, disc)
        game.write(MAP, data)
    return MAP


def local_iso():
    paths = INPUTS/'paths.json'
    if paths.exists():
        saved = json.loads(paths.read_text(encoding='utf-8')).get('iso')
        if saved and Path(saved).is_file():
            return Path(saved)
    if (INPUTS/'game.iso').is_file():
        return INPUTS/'game.iso'
    images = sorted(p for p in game.ROOT.glob('*') if p.suffix.lower() == '.iso' and p.is_file())
    game.require(len(images) == 1, 'Specify the GALE01 revision 2 disc with --iso')
    return images[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, help='Path to the uncompressed ISO')
    parser.add_argument('--check', action='store_true', help='Verify the cached map without downloading')
    args = parser.parse_args()
    disc = game.inspect(args.iso or local_iso())
    path = prepare(disc, offline=args.check)
    print(f'Validated {FUNCTIONS:,} functions for GALE01 revision 2 at {path}')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as exc:
        sys.exit(f'Melee analysis failed: {exc}')
