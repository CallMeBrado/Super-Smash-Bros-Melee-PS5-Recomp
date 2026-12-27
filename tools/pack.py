# SPDX-License-Identifier: GPL-3.0-or-later
"""Create a homebrew title strictly from the files listed here."""
import hashlib
import json
from pathlib import Path
import struct
import zipfile
import zlib

from tools import game, launch_art, secure_transport


def icon():
    """Render a simple three-facet mark directly into a 512px RGBA PNG."""
    def chunk(tag, data):
        return struct.pack('>I', len(data))+tag+data+struct.pack('>I', zlib.crc32(tag+data))
    size = 512
    pixels = bytearray()
    for row in range(size):
        pixels.append(0)
        for col in range(size):
            x, y = col - 256, row - 256
            r = min(255, (x*x+y*y)//400)
            color = (37-r//9, 27-r//13, 89-r//4)
            if abs(y+93)+abs(x)*.56 < 85:
                color = (109-y//3, 232-y//9, 255)
            elif 7 < abs(x) <= 152 and .56*abs(x)+7 < y+93 < .56*abs(x)+179:
                color = (73, 128-y//4, 250) if x < 0 else (160-y//4, 90-y//5, 255)
            pixels.extend((*color, 255))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            +chunk(b'IDAT', zlib.compress(pixels, 9))+chunk(b'IEND', b''))


def metadata(cfg):
    param = json.loads(Path('platform/param.json').read_text())
    title = cfg['title_id']
    param.update(titleId=title, conceptId=title[4:], contentVersion=cfg['version'],
                 contentId=f'UP9000-{title}_00-GCFRAMEWORK00001',
                 localizedParameters={'defaultLanguage':'en-US', 'en-US':{'titleName':cfg['name']}})
    return json.dumps(param, indent=2)+'\n'


def paths(slug, cfg):
    title = cfg['title_id']
    return Path('build')/slug/'setup'/title, Path('dist')/f'{title}-{cfg["version"]}.zip'


def notices(transport=True):
    gl = Path('.local/opengl')
    files = {'LICENSE':Path('LICENSE'), 'gcn-recomp.txt':Path('docs/GCN-LICENSE.txt'),
             'opengl/LICENSE':gl/'LICENSE', 'opengl/THIRD_PARTY_NOTICES.md':gl/'THIRD_PARTY_NOTICES.md'}
    # Keep this explicit so an unrelated file in the local SDK cannot
    # silently become part of an installable title.
    components = ('Dear-ImGui NanoVG OpenGNM-PSBC OpenGNM SDL2 Sokol-Samples Sokol '
                  'SPIRV-Headers vecmath VK-GL-CTS Vulkan-Headers').split()
    mesa = ('Apache-2.0 BSL-1.0 GPL-1.0-or-later GPL-2.0-only MIT SGI-B-2.0 '
            'exceptions/Linux-Syscall-Note').split()
    for name in [*(s+'.txt' for s in components), *('Mesa/'+s for s in mesa)]:
        files['opengl/LICENSES/'+name] = gl/'LICENSES'/name
    if transport:
        files['mbedtls.txt'] = secure_transport.SOURCE/'LICENSE'
        files['ca-bundle.txt'] = Path('docs/ca-bundle.txt')
    return files


def artwork(slug):
    custom = Path('.local/inputs')/slug/'icon0.png'
    art = custom.read_bytes() if custom.exists() else icon()
    game.require(art.startswith(b'\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR'+struct.pack('>II',512,512)),
                 'icon0.png must be a 512 x 512 PNG')
    return {'sce_sys/icon0.png': art, **launch_art.members(slug)}


def publish(slug, cfg, signed, libc):
    root, archive = paths(slug, cfg)
    members = {'eboot.bin': signed.read_bytes(), 'sce_module/libc.prx':libc.read_bytes(),
               'sce_sys/param.json':metadata(cfg).encode(), **artwork(slug)}
    members.update({'licenses/'+key:p.read_bytes() for key,p in notices().items()})
    for key, data in members.items():
        game.write(root/key, data)
    # A folder install and the ZIP must agree after a rebuild without art.
    for key in launch_art.BACKDROPS:
        if key not in members:
            (root/key).unlink(missing_ok=True)
    archive.parent.mkdir(exist_ok=True)
    tmp = archive.with_suffix('.zip.part')
    with zipfile.ZipFile(tmp, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=5) as z:
        for key in sorted(members):
            z.writestr(f'{root.name}/{key}', members[key])
    verify(slug, cfg, tmp)
    tmp.replace(archive)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    game.write(archive.with_suffix('.zip.sha256'), f'{digest}  {archive.name}\n')
    print(f'PS5 folder: {root.resolve()}\nZIP: {archive.resolve()}\nSHA-256: {digest}')
    return archive


def verify(slug, cfg, candidate=None):
    root, archive = paths(slug, cfg)
    if candidate is None:
        digest = archive.with_suffix('.zip.sha256').read_text().split()[0]
        game.require(digest == hashlib.sha256(archive.read_bytes()).hexdigest(), 'ZIP checksum mismatch')
    art = artwork(slug)
    allowed = {'eboot.bin', 'sce_module/libc.prx', 'sce_sys/param.json', *art}
    allowed.update('licenses/'+key for key in notices())
    with zipfile.ZipFile(candidate or archive) as z:
        game.require(sorted(z.namelist()) == sorted(f'{root.name}/{key}' for key in allowed),
                     'Unexpected files or title ID in package')
        for key in allowed:
            data = z.read(f'{root.name}/{key}')
            game.require(data and data == (root/key).read_bytes(), f'Package differs from build: {key}')
            if key in art:
                game.require(data == art[key], f'Stale PS5 artwork: {key}')
        game.require(z.read(root.name+'/sce_sys/param.json') == metadata(cfg).encode(), 'Stale game profile')
    print(f'{root.name}: verified {len(allowed)} packaged files')
