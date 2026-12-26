# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only inspection, title configuration and per-title generated headers."""
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import struct
import tomllib

ROOT = Path(__file__).resolve().parents[1]
GAMES = ROOT / 'games'
MAX_DISC = 1459978240
BUTTONS = ['-', 'L3', 'R3', 'Options', 'Up', 'Right', 'Down', 'Left',
           'L2', 'R2', 'L1', 'R1', 'Triangle', 'Circle', 'Cross', 'Square']
DEFAULT_KEYS = ['Cross','Circle','Square','Triangle','R1','L2','R2','Options','Up','Right','Down','Left']


def require(test, reason):
    if not test:
        raise ValueError(reason)


def write(path, data):
    if isinstance(data, str):
        data = data.encode()
    if path.exists() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix+'.part')
    tmp.write_bytes(data)
    tmp.replace(path)


def slug_path(slug):
    require(re.fullmatch('[a-z][a-z0-9_-]{0,39}', slug), 'Use a lowercase title slug, e.g. studio-demo')
    require(not re.fullmatch(r'con|prn|aux|nul|com[0-9]|lpt[0-9]',slug), 'Reserved directory name')
    path = GAMES / slug
    require(path.resolve().parent == GAMES.resolve(), 'Title directory outside games/')
    return path


@dataclass(frozen=True)
class Disc:
    disc_id: str
    disc_number: int
    revision: int
    entry: int
    dol_sha256: str
    files: int
    dol: bytes

    def identity(self):
        return {k:getattr(self,k) for k in ('disc_id','disc_number','revision','entry','dol_sha256')}


def inspect(path):
    size=path.stat().st_size
    require(0x2440 <= size <= MAX_DISC, 'Expected an uncompressed GameCube ISO')
    with path.open('rb') as f:
        def read(offset, count):
            require(offset+count<=size, 'Disc range outside image')
            f.seek(offset)
            data=f.read(count)
            require(len(data)==count, 'Short disc read')
            return data

        hdr=read(0,0x440)
        require(hdr[28:32]==bytes.fromhex('c2339f3d') and re.fullmatch(rb'[A-Z0-9]{6}',hdr[:6]),
                'Invalid GameCube disc header')
        require(b'\0' in hdr[32:0x420], 'Unterminated disc title')
        dol,fst,length,capacity=struct.unpack_from('>4I',hdr,0x420)
        require(min(dol,fst)>=0x2440 and 12<=length<=capacity<0x17fe000, 'Invalid boot layout')
        ceiling=(0x817fe000-capacity)&~31
        table=read(fst,length)
        count=struct.unpack_from('>I',table,8)[0]
        require(table[:8]==bytes([1])+bytes(7) and 1<=count<=length//12, 'Invalid filesystem root')
        dirs=[(0,count)]
        files=0
        for i in range(1,count):
            while dirs[-1][1]==i:
                dirs.pop()
            kind,offset,n=struct.unpack_from('>3I',table,i*12)
            pos=count*12+(kind & 0xffffff)
            require(pos<length and table.find(b'\0',pos)>pos, f'Bad filename at entry {i}')
            if kind>>24:
                require(kind>>24==1 and offset==dirs[-1][0] and i<n<=dirs[-1][1], f'Bad directory {i}')
                dirs.append((i,n))
            else:
                require(offset+n<=size, f'File {i} extends beyond disc')
                files+=1

        h=read(dol,256)
        offsets=struct.unpack_from('>18I',h)
        starts=struct.unpack_from('>18I',h,0x48)
        sizes=struct.unpack_from('>18I',h,0x90)
        bss,zero,entry=struct.unpack_from('>3I',h,0xd8)
        require(not zero or 0x80000000<=bss and bss+zero<=ceiling,'BSS outside usable RAM')
        found=False
        end=256
        for i,(offset,address,n) in enumerate(zip(offsets,starts,sizes)):
            if not n:
                continue
            require(offset>=256 and offset+n<=24*1024*1024 and
                    0x80000000<=address and address+n<=ceiling, f'Invalid DOL section {i}')
            found |= i<7 and address<=entry and entry+4<=address+n
            end=max(end,offset+n)
        require(found and entry%4==0,'DOL entry is not an aligned text address')
        require(dol+end<=fst or fst+length<=dol,'Overlapping executable and FST')
        data=read(dol,end)
        return Disc(hdr[:6].decode(),hdr[6],hdr[7],entry,hashlib.sha256(data).hexdigest(),files,data)


def validate(params):
    required={'name','title_id','version','disc_id','disc_number','revision','entry','dol_sha256'}
    require(required<=params.keys(), f'Missing fields: {sorted(required-params.keys())}')
    require(not (params.keys()-required-{'buttons','wrap','report_project'}), 'Unsupported game.toml field')
    require(isinstance(params['name'], str) and 1<=len(params['name'])<=64 and
            params['name'].isascii() and params['name'].isprintable() and params['name'].strip(),
            'Use a display name of 1-64 printable ASCII characters')
    for key,pat in (('title_id','PPSA[0-9]{5}'),('disc_id','[A-Z0-9]{6}'),
                    ('version',r'[0-9]{2}\.[0-9]{3}\.[0-9]{3}'),('dol_sha256','[0-9a-f]{64}')):
        require(type(params[key]) is str and re.fullmatch(pat,params[key]), f'Invalid {key}')
    for key in ('disc_number','revision'):
        require(type(params[key]) is int and 0<=params[key]<=255,f'Invalid {key}')
    n=params['entry']
    require(type(n) is int and n%4==0 and 0x80000000<=n<0x817fe000,'Invalid entry')
    project=report_project(params)
    require(type(project) is str and re.fullmatch(r'[a-z0-9][a-z0-9-]{0,39}',project),
            'Invalid report_project (1-40 lowercase letters, digits or hyphens, no leading hyphen)')
    keys=params.get('buttons',DEFAULT_KEYS)
    require(type(keys) is list and len(keys)==12 and all(k in BUTTONS[1:] for k in keys)
            and len(set(keys))==12, 'Expected 12 distinct supported button names')
    wrap=params.get('wrap',[])
    require(type(wrap) is list and all(type(a) is int and a%4==0 and
            0x80000000<=a<0x81800000 for a in wrap) and len(set(wrap))==len(wrap),
            'Invalid or duplicate hook address')
    return params


def report_project(cfg):
    return cfg.get('report_project', cfg['title_id'].lower()+'-ps5')


def unique_title(slug,cfg):
    for p in GAMES.glob('*/game.toml'):
        if p.parent.name==slug:
            continue
        other=tomllib.loads(p.read_text(encoding='utf-8-sig'))
        if other.get('title_id')==cfg['title_id']:
            raise ValueError(f"{cfg['title_id']} already belongs to {p.parent.name}. Use separate IDs and saves.")
        if other.get('title_id') and report_project(other)==report_project(cfg):
            raise ValueError(f"Report project {report_project(cfg)} already belongs to {p.parent.name}.")


def load(slug):
    cfg=validate(tomllib.loads((slug_path(slug)/'game.toml').read_text(encoding='utf-8-sig')))
    unique_title(slug,cfg)
    return cfg


def check_disc(cfg, disc):
    for key,value in disc.identity().items():
        require(cfg[key]==value,f'Wrong game or revision ({key} differs from game.toml)')


def create(slug,title,name,disc):
    folder=slug_path(slug)
    require(not folder.exists(), f'{folder} already exists')
    project=slug.replace('_','-')
    if not project.endswith('-ps5'):
        project=project+'-ps5' if len(project)<=36 else project
    cfg=validate(dict(name=name,title_id=title,version="01.000.000",report_project=project,**disc.identity()))
    unique_title(slug,cfg)
    text=''.join(f'{k} = {json.dumps(v) if k!="entry" else hex(v)}\n' for k,v in cfg.items())
    text+='\n# A, B, X, Y, Z, L, R, Start, Up, Right, Down, Left\n'
    text+='buttons = '+json.dumps(DEFAULT_KEYS)+'\nwrap = []\n'
    folder.mkdir(parents=True)
    write(folder/'game.toml',text)
    write(folder/'README.md',f'# {name}\n\nAdd title-specific C/C++ files under src/. See the framework README for analysis inputs.\n')
    return folder


def header(cfg):
    title=cfg['title_id']
    defines={'TITLE':cfg['name'],'DISC_ID':cfg['disc_id'],'DISC_NUMBER':cfg['disc_number'],
             'REVISION':cfg['revision'],'DOL_SHA256':cfg['dol_sha256'],'TITLE_ID':title,
             'REPORT_PROJECT':report_project(cfg),
             'REPORT_VERSION':'.'.join(str(int(v)) for v in cfg.get('version','01.000.000').split('.')),
             'DATA_DIR':'/data/gcf-'+title.lower(),'GAME_DIR':'/app0/game'}
    keys=','.join(str(BUTTONS.index(k)) for k in cfg.get('buttons',DEFAULT_KEYS))
    return ('#pragma once\n'+''.join(f'#define GCF_{k} {json.dumps(v)}\n' for k,v in defines.items())
            +f'#define GCF_ENTRY 0x{cfg["entry"]:08x}u\n#define GCF_DEFAULT_KEYS {{{keys}}}\n')
