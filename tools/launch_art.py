# SPDX-License-Identifier: GPL-3.0-or-later
"""Encode a prepared RGBA frame for the two PS5 launch surfaces.

The binary layout matches the Double Dash and Pokopia launch backdrops.
The encoder is only needed when preparing new artwork.
"""
import argparse
from pathlib import Path
import struct

from tools import game

BACKDROPS = ('sce_sys/pic0.dds', 'sce_sys/pic1.dds')
WIDTH, HEIGHT = 3840, 2160
BLOCK_BYTES = (WIDTH // 4) * (HEIGHT // 4) * 16
# DX10 BC7_UNORM, one 2D texture, straight alpha and no additional mips.
HEADER = struct.pack('<4s36I', b'DDS ', 124, 0xa1007, HEIGHT, WIDTH, BLOCK_BYTES, 1, 1,
                     *([0] * 11), 32, 4, int.from_bytes(b'DX10', 'little'),
                     *([0] * 5), 0x1000, 0, 0, 0, 0, 98, 3, 0, 1, 1)


def validate(data):
    game.require(len(data) == len(HEADER) + BLOCK_BYTES and data.startswith(HEADER),
                 'Expected a 3840x2160 BC7 launch texture')


def members(slug):
    source = Path('.local/inputs') / slug / 'launch.dds'
    if not source.exists():
        return {}
    data = source.read_bytes()
    validate(data)
    return dict.fromkeys(BACKDROPS, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('slug')
    parser.add_argument('frame', type=Path, help='One 3840x2160 RGBA8 frame from FFmpeg')
    args = parser.parse_args()
    game.load(args.slug)
    game.require(args.frame.stat().st_size == WIDTH * HEIGHT * 4, 'Wrong RGBA frame size')
    import etcpak
    dds = HEADER + etcpak.compress_bc7(args.frame.read_bytes(), WIDTH, HEIGHT)
    validate(dds)
    target = Path('.local/inputs') / args.slug / 'launch.dds'
    game.write(target, dds)
    print(f'Prepared {target} ({len(dds):,} bytes)')


if __name__ == '__main__':
    main()
