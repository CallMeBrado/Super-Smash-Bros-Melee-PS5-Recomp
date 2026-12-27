# SPDX-License-Identifier: GPL-3.0-or-later
"""Test PS5 metadata packaging without a disc, GPU or texture encoder."""
from contextlib import chdir
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import launch_art, pack


class LaunchArtTests(unittest.TestCase):
    def setUp(self):
        (ROOT/'build').mkdir(exist_ok=True)
        temp = self.enterContext(tempfile.TemporaryDirectory(dir=ROOT/'build'))
        self.enterContext(chdir(temp))
        self.enterContext(patch.object(pack, 'notices', return_value={}))
        self.enterContext(patch.object(pack, 'metadata', return_value='{}'))
        self.cfg = dict(title_id='PPSA98992', version='01.000.000')
        self.source = Path('.local/inputs/test')
        self.source.mkdir(parents=True)
        self.frame = self.source/'launch.dds'
        self.icon = pack.icon()
        (self.source/'icon0.png').write_bytes(self.icon)
        self.stub = Path('stub')
        self.stub.write_bytes(b'test')
        self.stage, self.zip = pack.paths('test', self.cfg)

    def publish(self):
        pack.publish('test', self.cfg, self.stub, self.stub)
        pack.verify('test', self.cfg)

    def test_launch_surfaces_and_fallback(self):
        self.assertEqual(len(launch_art.HEADER), 148)
        data = launch_art.HEADER + bytes(8294400)
        self.frame.write_bytes(data)
        self.publish()
        with zipfile.ZipFile(self.zip) as z:
            for key in launch_art.BACKDROPS:
                self.assertEqual(z.read(f'{self.stage.name}/{key}'), data)
            self.assertEqual(z.read(f'{self.stage.name}/sce_sys/icon0.png'), self.icon)
        self.frame.write_bytes(data[:-1]+b'x')
        with self.assertRaisesRegex(ValueError, 'Stale PS5 artwork'):
            pack.verify('test', self.cfg)
        self.frame.unlink()
        (self.source/'icon0.png').unlink()
        self.publish()
        for key in launch_art.BACKDROPS:
            self.assertFalse((self.stage/key).exists())

    def test_invalid_art(self):
        for data in (launch_art.HEADER, bytes(148+8294400)):
            self.frame.write_bytes(data)
            with self.assertRaisesRegex(ValueError, 'BC7'):
                self.publish()
        self.frame.unlink()
        (self.source/'icon0.png').write_bytes(b'invalid')
        with self.assertRaisesRegex(ValueError, '512 x 512'):
            self.publish()


if __name__ == '__main__':
    unittest.main()
