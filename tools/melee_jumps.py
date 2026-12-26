# SPDX-License-Identifier: GPL-3.0-or-later
"""Pair the five GALE01 setjmp sites with native continuations in their callers."""
from tools.game import require, write

# Function start -> instruction immediately after the guest setjmp.
CALLERS = {0x801C8318:0x801C8384, 0x801C83D0:0x801C843C, 0x801C84A4:0x801C8510,
           0x803B51C8:0x803B5228, 0x803B6BE4:0x803B6C34}


def bind(units, out):
    found = set()
    result = []
    for path in units:
        data = path.read_bytes()
        if b'fn_803227CC(c);' not in data:
            result.append(path)
            continue
        code = data.decode('utf-8').replace('\r\n','\n')
        for caller, pc in CALLERS.items():
            entry = f'void fn_{caller:08X}(CPU* c) {{'
            if entry not in code:
                continue
            site = f'c->lr = 0x{pc:08X}u; fn_803227CC(c);'
            start = code.index(entry)
            end = code.index('\n}', start)
            require(caller not in found and code[start:end].count(site)==1,
                    f'Unexpected Melee jump site at {pc-4:08X}')
            found.add(caller)
            # Clang cleanup also covers the early returns before setjmp.
            code = code.replace(entry,entry+'\n    MeleeJump jump __attribute__((cleanup(melee_disarm))) = {0};')
            code = code.replace(site, f'c->lr = 0x{pc:08X}u; melee_arm(&jump,c); '
                                'if (GCN_SETJMP(jump.native) == 0) fn_803227CC(c);')
        require(code.count('fn_803227CC(c);')==code.count('melee_arm(&jump,c);'),
                'Additional unbound Melee setjmp call')
        generated = out/'jumps'/path.name
        write(generated, '#include "melee_jump.h"\n'+code)
        result.append(generated)
    require(found==set(CALLERS), 'Missing GALE01 setjmp caller')
    return result
