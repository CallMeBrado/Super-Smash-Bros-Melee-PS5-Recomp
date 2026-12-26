# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the profile tools with Pulse and a second synthetic disc only."""
from contextlib import chdir
import hashlib
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import demo_disc, game

DOL, FST = 0x2800, 0x3000


def second_disc():
    # Change the identity and code layout. Include one data section after
    # a gap, plus a nested file outside the DOL, to exercise both extents.
    data = bytearray(demo_disc.image())
    data[:8] = b'GCFX02\x01\x03'
    for offset in (0x48, 0xe0):
        struct.pack_into('>I', data, DOL + offset, 0x80006000)
    for offset, value in ((0, 0x200), (0x48, 0x80008000), (0x90, 4)):
        struct.pack_into('>I', data, DOL + offset + 7 * 4, value)
    data[DOL + 0x200:DOL + 0x204] = b'DATA'
    table = struct.pack('>9I', 0x01000000, 0, 3, 0x01000000, 0, 3, 4, 0x3800, 4)
    table += b'dir\0file\0'
    struct.pack_into('>II', data, 0x428, len(table), 64)
    data[FST:FST + len(table)] = table
    data[0x3800:0x3804] = b'FILE'
    return data


class ProfileTests(unittest.TestCase):
    def setUp(self):
        (ROOT / 'build').mkdir(exist_ok=True)
        folder = self.enterContext(tempfile.TemporaryDirectory(dir=ROOT / 'build'))
        self.enterContext(chdir(folder))
        games = Path(folder) / 'games'
        (games / 'pulse').mkdir(parents=True)
        shutil.copyfile(ROOT / 'games/pulse/game.toml', games / 'pulse/game.toml')
        self.enterContext(patch.object(game, 'GAMES', games))
        self.pulse = game.load('pulse')

    def inspect(self, data):
        path = Path('test.iso')
        path.write_bytes(data)
        return game.inspect(path)

    def test_demo_matches_checked_in_profile(self):
        path = demo_disc.generate()
        self.assertEqual(path.read_bytes(), demo_disc.image())
        disc = game.inspect(path)
        game.check_disc(self.pulse, disc)
        self.assertEqual(disc.files, 0)
        self.assertEqual(disc.dol, demo_disc.image()[DOL:DOL + 0x10c])
        self.assertIn(disc.entry, self.pulse['wrap'])
        path.write_bytes(b'partial')
        self.assertEqual(demo_disc.generate().read_bytes(), demo_disc.image())
        self.assertFalse(path.with_suffix('.iso.part').exists())

    def test_second_title_is_independent(self):
        data = second_disc()
        disc = self.inspect(data)
        self.assertEqual(disc.files, 1)
        expected = hashlib.sha256(data[DOL:DOL + 0x204]).hexdigest()
        self.assertEqual(disc.identity(), dict(disc_id='GCFX02', disc_number=1,
                         revision=3, entry=0x80006000, dol_sha256=expected))
        folder = game.create('second', 'PPSA98002', 'Second "Test"', disc)
        self.assertEqual({p.name for p in folder.iterdir()}, {'game.toml', 'README.md'})
        cfg = game.load('second')
        game.check_disc(cfg, disc)
        self.assertEqual(cfg['buttons'], game.DEFAULT_KEYS)
        header = game.header(cfg)
        self.assertIn(r'#define GCF_TITLE "Second \"Test\""', header)
        self.assertIn('#define GCF_ENTRY 0x80006000u', header)
        self.assertIn('#define GCF_DATA_DIR "/data/gcf-ppsa98002"', header)
        self.assertNotIn('/data/gcf-ppsa98002', game.header(self.pulse))
        self.assertEqual(game.load('pulse'), self.pulse)
        data[0x3800] ^= 1  # Disc files are outside the executable fingerprint.
        game.check_disc(cfg, self.inspect(data))
        data[DOL + 0x203] ^= 1
        with self.assertRaisesRegex(ValueError, 'dol_sha256'):
            game.check_disc(cfg, self.inspect(data))

    def test_existing_slug_and_title_id_are_protected(self):
        disc = self.inspect(second_disc())
        with self.assertRaisesRegex(ValueError, 'already exists'):
            game.create('pulse', 'PPSA98002', 'Other', disc)
        with self.assertRaisesRegex(ValueError, 'already belongs'):
            game.create('other', self.pulse['title_id'], 'Other', disc)
        self.assertFalse(game.slug_path('other').exists())
        folder = game.create('other', 'PPSA98002', 'Other', disc)
        path = folder / 'game.toml'
        path.write_text(path.read_text().replace('PPSA98002', self.pulse['title_id']))
        for slug in ('pulse', 'other'):
            with self.subTest(slug=slug), self.assertRaisesRegex(ValueError, 'already belongs'):
                game.load(slug)

    def test_dashboard_projects(self):
        self.assertIn('#define GCF_REPORT_PROJECT "pulse-ps5"', game.header(self.pulse))
        self.assertIn('#define GCF_REPORT_VERSION "2.3.14"', game.header(dict(self.pulse, version="02.003.014")))
        disc = self.inspect(second_disc())
        folder = game.create('two_words', 'PPSA98002', 'Demo', disc)
        self.assertEqual(game.report_project(game.load('two_words')), 'two-words-ps5')
        with self.assertRaisesRegex(ValueError, 'already belongs'):
            game.create('two-words', 'PPSA98003', 'New', disc)
        file = folder/'game.toml'
        file.write_text(file.read_text().replace('two-words-ps5','pulse-ps5'))
        with self.assertRaisesRegex(ValueError, 'already belongs'):
            game.load('two_words')
        legacy = self.pulse.copy()
        del legacy['report_project']
        self.assertEqual(game.report_project(legacy), 'ppsa98991-ps5')
        for invalid in ('', '-bad', 'Hi', 'a&b', 'a_b', 'x'*41, 'unsafe\n', 1):
            with self.subTest(project=invalid), self.assertRaisesRegex(ValueError, 'Invalid report_project'):
                game.validate(dict(legacy, report_project=invalid))

    def test_each_identity_field_is_checked(self):
        disc = self.inspect(demo_disc.image())
        for field, value in self.inspect(second_disc()).identity().items():
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, field):
                game.check_disc({**self.pulse, field: value}, disc)

    def test_invalid_profile(self):
        for slug in ('../title', 'a/b', 'con', 'lpt2', 'Title', ''):
            with self.subTest(slug=slug), self.assertRaises(ValueError):
                game.slug_path(slug)
        for change in (dict(unknown=True), dict(name='x\ny'), dict(title_id='PPSA0000'),
                       dict(version='1.0'), dict(disc_number=True), dict(revision=256),
                       dict(entry=0x80004001), dict(dol_sha256='z' * 64),
                       dict(buttons=['Cross'] * 12), dict(buttons=game.DEFAULT_KEYS[:-1] + ['?']),
                       dict(wrap=[0x80004000] * 2), dict(wrap=[0x81800000])):
            with self.subTest(change=change), self.assertRaises(ValueError):
                game.validate({**self.pulse, **change})

    def test_invalid_disc(self):
        for offset, word, reason in (
            (28, 0, 'disc header'),
            (0x42c, 12, 'boot layout'),
            (FST + 8, 0, 'filesystem root'),
            (FST + 16, 2, 'directory'),
            (FST + 24, 99, 'filename'),
            (FST + 28, 0x3fff, 'beyond disc'),
            (DOL, 4, 'DOL section'),
            (DOL + 0x48, 0x817fe000, 'DOL section'),
            (DOL + 0xd8, 0x81800000, 'BSS'),
            (DOL + 0xe0, 0x80006001, 'aligned text'),
            (DOL + 0xe0, 0x80008000, 'aligned text'),
            (DOL + 7 * 4, FST - DOL, 'Overlapping'),
        ):
            data = second_disc()
            struct.pack_into('>I', data, offset, word)
            with self.subTest(offset=offset, word=word), self.assertRaisesRegex(ValueError, reason):
                self.inspect(data)
        with self.assertRaisesRegex(ValueError, 'outside image'):
            self.inspect(demo_disc.image()[:FST + 11])


if __name__ == '__main__':
    unittest.main()
