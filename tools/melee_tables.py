# SPDX-License-Identifier: GPL-3.0-or-later
"""Derive Melee's scheduler hints from its matching function map and local disc."""
import argparse
from pathlib import Path
import re
import struct
import sys

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools import game, melee_symbols
HLE = ('OSSaveContext', 'OSLoadContext', 'OSReport', 'OSPanic')
NEEDED = {*HLE, 'SelectThread', 'OSEnableInterrupts', 'OSDisableInterrupts'}


def scheduler_functions(symbols):
    functions = {}
    pattern = re.compile(r'^(\S+) = \.text:0x([\da-fA-F]+); // (.*)$')
    with symbols.open(encoding='utf-8-sig') as source:
        for line in source:
            match = pattern.match(line)
            if not match or match[1] not in NEEDED:
                continue
            attrs = dict(x.split(':', 1) for x in match[3].split() if ':' in x)
            name = match[1]
            addr, size = int(match[2], 16), int(attrs.get('size', '0'), 16)
            game.require(name not in functions and attrs.get('type') == 'function' and
                         size > 0 and (addr | size) & 3 == 0, f'Invalid scheduler symbol {name}')
            functions[name] = addr, size
    missing = NEEDED.difference(functions)
    game.require(not missing, f'Missing scheduler symbols: {sorted(missing)}')
    return functions


def scheduler_branch(dol, functions):
    """Find the interruptible inner wait on the runnable-thread bitmap."""
    base, size = functions['SelectThread']
    for i in range(7):
        offset = struct.unpack_from('>I', dol, i * 4)[0]
        address = struct.unpack_from('>I', dol, 0x48 + i * 4)[0]
        length = struct.unpack_from('>I', dol, 0x90 + i * 4)[0]
        if address <= base and base + size <= address + length:
            words = struct.unpack_from(f'>{size // 4}I', dol, offset + base - address)
            break
    else:
        raise ValueError('SelectThread is outside executable sections')

    def calls(index, name):
        # Relative bl. The displacement is a signed 26-bit byte count.
        instruction = words[index]
        delta = (instruction & 0x03fffffc) ^ 0x02000000
        return (instruction & 0xfc000003 == 0x48000001 and
                base + index * 4 + delta - 0x02000000 == functions[name][0])

    for name in ('OSSaveContext', 'OSLoadContext'):
        game.require(any(calls(i, name) for i in range(len(words))),
                     f'SelectThread does not call {name}. Check the symbol map.')
    # Only fast-forward the loop while interrupts are enabled. The outer
    # masked check and all gameplay branches keep normal IRQ accounting.
    matches = []
    for i in range(1, len(words) - 4):
        load, compare, branch = words[i:i+3]
        if (calls(i - 1, 'OSEnableInterrupts') and calls(i + 3, 'OSDisableInterrupts')
                and load >> 16 == 0x800d and compare == 0x28000000
                and branch == 0x4182fff8 and words[i+4] == load):
            matches.append(base + (i + 2) * 4)
    game.require(len(matches) == 1, 'Expected a single interruptible scheduler wait')
    return matches[0]


def generate(disc, symbols, output=melee_symbols.INPUTS/'recomp'):
    game.check_disc(game.load('melee'), disc)
    functions = scheduler_functions(symbols)
    idle = scheduler_branch(disc.dol, functions)
    save = functions['OSSaveContext'][0]
    game.write(output / 'hle.txt', '\n'.join(HLE) + '\n')
    game.write(output / 'special_calls.txt', f'{save:08X} OSSaveContext\n')
    game.write(output / 'idle.txt', f'{idle:08X} SelectThread\n')
    print(f'Melee scheduler: context save 0x{save:08X}, idle branch 0x{idle:08X}')
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path)
    parser.add_argument('--symbols', type=Path)
    args = parser.parse_args()
    disc = game.inspect(args.iso or melee_symbols.local_iso())
    symbols = args.symbols or melee_symbols.prepare(disc, offline=True)
    generate(disc, symbols)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as exc:
        sys.exit(f'Cannot configure Melee scheduler: {exc}')
