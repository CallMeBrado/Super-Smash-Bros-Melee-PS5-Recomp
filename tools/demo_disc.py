# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate a tiny, original PowerPC test image. No proprietary assets or SDK."""
from pathlib import Path
import struct
from tools.game import write


def image():
    data=bytearray(0x4000)
    data[:6]=b'GCFD01'
    struct.pack_into('>I',data,28,0xc2339f3d)
    name=b'Pulse - native pipeline check'
    data[32:32+len(name)]=name
    dol,fst=0x2800,0x3000
    struct.pack_into('>4I',data,0x420,dol,fst,12,32)
    struct.pack_into('>3I',data,fst,0x01000000,0,1)
    # r3 holds the animation phase. The native adapter supplies the elapsed
    # frame count in r4. add r3,r3,r4 / andi. r3,r3,255 / blr
    code=struct.pack('>3I',0x7c632214,0x706300ff,0x4e800020)
    text=0x80004000
    struct.pack_into('>I',data,dol,256)
    struct.pack_into('>I',data,dol+0x48,text)
    struct.pack_into('>I',data,dol+0x90,len(code))
    struct.pack_into('>3I',data,dol+0xd8,0x80005000,32,text)
    data[dol+256:dol+256+len(code)]=code
    return bytes(data)


def generate():
    path=Path('build/pulse/pulse.iso')
    write(path,image())
    return path
