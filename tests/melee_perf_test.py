# SPDX-License-Identifier: GPL-3.0-or-later
"""Check benchmark accounting without a disc or console."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.melee_stats import fights, presentation, summarize


def window(frame, *, major=0x18, minor=1, capture=0, micros=1000000, frames=60):
    return dict(major=major, minor=minor, capture=capture, match_frame=frame,
                window_us=micros, gx=frames, vi=60, over25=1, max_us=29000)


class PerfTests(unittest.TestCase):
    def test_exclude_boundaries_and_captures(self):
        data = [window(0, major=0), window(30), window(90),
                window(150, capture=1), window(210), window(270),
                window(0, minor=2), window(10, minor=3), window(70, minor=3, frames=35),
                window(90, minor=3, micros=300000)]
        a,b = list(fights(data))
        self.assertEqual((a[0],a[2],b[0],b[2]),('Demo A','transition','Demo B','cut short'))
        self.assertEqual(summarize(a[1]),dict(seconds=2,fps=60,vi=60,simulation=60,low=60,long=2,peak=29))
        result=summarize(b[1])
        self.assertEqual((result['fps'],result['simulation']),(35,60))

    def test_display_repeats_and_interpolation(self):
        base = dict(window(60), output=120)
        stats = presentation([(base,60)])
        self.assertEqual((stats['rendered'],stats['repeats'],stats['added']), (60,60,0))
        mid = dict(window(120), output=120, midpoints=58)
        stats = presentation([(base,60),(mid,60)])
        self.assertEqual((stats['rendered'],stats['repeats'],stats['added']), (89,31,29))
        self.assertEqual(stats['minimum'], 60)
        self.assertEqual(summarize([(mid,60)])['simulation'],60)

    def test_reset_and_real_duration(self):
        data=[window(10),window(73,micros=1050000,frames=63),window(0),window(60)]
        a,b=list(fights(data))
        self.assertEqual(len(a[1]),1)
        self.assertEqual(len(b[1]),1)
        self.assertAlmostEqual(summarize(a[1])['fps'],60.0)


if __name__=='__main__':
    unittest.main()
