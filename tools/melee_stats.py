# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize full consecutive gameplay windows from a local Melee perf.csv."""
import argparse
import csv
from pathlib import Path

SCENES = {(3,1): 'Classic round one', (0x18,1): 'Demo A', (0x18,3): 'Demo B', (2,2): 'Versus', (0x1c,2): 'Training'}


def parse(path):
    with path.open(encoding='ascii',newline='') as f:
        rows=csv.DictReader(f)
        if not rows.fieldnames or 'match_frame' not in rows.fieldnames:
            raise ValueError('Expected the scene-aware Melee benchmark CSV')
        for row in rows:
            if None in row or None in row.values():
                raise ValueError('Incomplete row. Retrieve the file between writes.')
            yield {k:int(v,16 if k in ('major','minor') else 10) for k,v in row.items()}


def fights(rows):
    previous=None
    active=None
    for r in rows:
        scene=SCENES.get((r['major'],r['minor']))
        if scene is None or scene!=active or (previous and r['match_frame']<previous['match_frame']):
            if active: yield active, windows, 'transition'
            active=scene
            windows=[]
            previous=None
        if active and previous and r['window_us']>=950000 and not r['capture'] and not previous['capture']:
            windows.append((r,r['match_frame']-previous['match_frame']))
        previous=r
    if active: yield active,windows,'cut short'


def summarize(windows):
    sec=sum(r['window_us'] for r,_ in windows)/1e6
    return dict(seconds=sec, fps=sum(r['gx'] for r,_ in windows)/sec,
                vi=sum(r['vi'] for r,_ in windows)/sec,
                simulation=sum(delta for _,delta in windows)/sec,
                low=min(r['gx']*1e6/r['window_us'] for r,_ in windows),
                long=sum(r['over25'] for r,_ in windows),
                peak=max(r['max_us'] for r,_ in windows)/1000)


def presentation(windows):
    """Each swap shows an original, an extra geometry pass, or a repeat."""
    sec=sum(r['window_us'] for r,_ in windows)/1e6
    gx=sum(r['gx'] for r,_ in windows)
    added=sum(r.get('midpoints',0) for r,_ in windows)
    output=sum(r['output'] for r,_ in windows)
    return dict(output=output/sec, rendered=(gx+added)/sec, added=added/sec,
                repeats=(output-gx-added)/sec,
                minimum=min((r['gx']+r.get('midpoints',0))*1e6/r['window_us'] for r,_ in windows))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', type=Path,nargs='+')
    parser.add_argument('--display', action='store_true', help='Separate game, extra geometry and repeated frames')
    parser.add_argument('--playing', action='store_true', help='Exclude windows with a stationary match counter')
    args=parser.parse_args()
    for path in args.csv:
        print(path)
        for label,items,ending in fights(parse(path)):
            if args.playing:
                items=[item for item in items if item[1]>0]
            print(label,ending, ('{seconds:.1f}s {fps:.2f} FPS, VI {vi:.2f} Hz, simulation {simulation:.2f}/s, '
                'slowest window {low:.2f} FPS, {long} gaps >25 ms, max {peak:.1f} ms').format(**summarize(items))
                 if items else 'no complete windows')
            if args.display and items:
                print(('  {output:.2f} swaps/s, {rendered:.2f} rendered FPS including '
                       '{added:.2f} interpolated/s, {repeats:.2f} repeats/s, '
                       'minimum {minimum:.2f} rendered FPS').format(**presentation(items)))
