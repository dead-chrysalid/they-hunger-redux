"""Does everything still happen? Touches each trigger and presses each button of the original maps and of a mega map,
each on a fresh map, and compares what follows: fired names, played scenes, spawned and dead monsters, moved things.

    python tools/scenes_test.py finale [they49 ...]          all areas of the mega map, or some
    python tools/scenes_test.py finale --only they49:12,15   some tries again
    options: --seconds 40    game time after each touch
             --workers 4     games at the same time (without windows, four at most for all who test)

A difference is reported when it is there in every run: each try is done twice in the original, and again in the mega map
if it differs. What the map does by itself is left out. The report is work/maps/<name>/scenes.txt.
"""
import argparse
import concurrent.futures as cf
import json
import os
import re
import shutil
import sys
import time
from collections import defaultdict
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import mega as M                # noqa: E402
import regress as R             # noqa: E402

USE = ('func_button', 'func_rot_button', 'func_breakable', 'func_pushable', 'momentary_rot_button')
TOUCH = ('trigger_once', 'trigger_multiple', 'trigger_teleport')


def tries(m, areas):
    """[(id, area, original map, touch or use, class, middle in the mega map, middle in the original)]"""
    out = []
    for n in areas:
        a = m.layout['areas'][n]
        turn, by = np.radians(float(a.get('yaw', 0))), np.array(a['offset'], float)
        c, s = np.cos(turn), np.sin(turn)
        i = 0
        for e in M.facts(m):
            k = e['keys']
            kind = k.get('classname', '')
            if e['root'] != n or 'v' not in e or kind not in USE + TOUCH or not any(k.get(x) for x in ('target', 'killtarget', 'message')):
                continue
            v = np.array(e['v'])
            at = (v.min(0) + v.max(0)) / 2
            x, y, z = at - by
            i += 1
            out.append((f'{n}:{i}', n, a.get('map', n), 'use' if kind in USE else 'touch', kind, at, np.array([x * c + y * s, y * c - x * s, z]), k.get('target') or k.get('killtarget') or k.get('message')))
    return out


def read(text):
    """{id: {'found': bool, 'events': {(kind, name, more): first time}, 'moved': {...}, 'player': [x, y, z]}}"""
    out, now = {}, None
    for l in text.splitlines():
        w = l.split(' ')
        if w[0] == 'try':
            now = {'found': w[2] == 'found', 'events': {}, 'moved': {}, 'done': False}
            out[w[1]] = now
        elif now is None:
            continue
        elif w[0] == 'moved':
            now['moved'][re.sub(r'_they\w+$', '', w[1].lower()), w[2]] = np.array([float(x) for x in w[3:6]])
        elif w[0] == 'player':
            now['player'] = np.array([float(x) for x in w[1:4]])
        elif w[0] == 'done':
            now['done'] = True
        elif re.match(r'[\d.]+$', w[0]) and not w[2].startswith('game_player'):
            # a name that two maps had has the area at its end
            now['events'].setdefault((w[1], *(re.sub(r'_they\w+$', '', x.lower()) for x in (w[2], ' '.join(w[3:])))), float(w[0]))
    return out


class Games:
    def __init__(self, m, seconds, workers):
        self.m, self.seconds, self.workers = m, seconds, workers
        sys.path.insert(0, str(HERE / 'scenes'))
        import stage
        code = os.environ.get('MEGA_CODE')
        self.programs = stage.programs(M.RUNTIME, Path(code)) if code else R.binaries(M.RUNTIME, False)
        self.boxes = []

    def box(self, i):
        b = R.sandbox(f'scenes-{self.m.name}{i}', M.RUNTIME, self.programs)
        folder = b / 'HungerRedux/maps' / self.m.name
        folder.mkdir(parents=True, exist_ok=True)
        for f, to in ((self.m.out / 'world.glb', 'world.glb'), (self.m.source / 'script.lua', 'script.lua')):
            if f.exists():
                shutil.copy2(f, folder / to)
        info = b / 'HungerRedux/gameinfo.txt'
        info.write_text(re.sub(r'max_edicts\s+\d+', 'max_edicts\t8192', info.read_text()))
        return b

    def one(self, i, label, part):
        """a game that does some tries, started again after one that broke it"""
        b = self.boxes[i]
        report, listed = b / f'{label}.txt', b / f'{label}.lst'
        report.unlink(missing_ok=True)
        left, broken = list(part), []
        while left:
            listed.write_text('\n'.join(' '.join(str(x) for x in l) for l in left) + '\n')
            (b / 'HungerRedux/regress.cfg').write_text(
                f'sv_cheats 1\nskill 1\nsys_ticrate 0\nhost_framerate 0.03\nsleeptime 0\ntest_scenes "{listed.as_posix()}" "{report.as_posix()}" {self.seconds}\n')
            with R.window(4, 'fast'):       # they take a whole core each: four on this computer, whoever starts them
                text, end = R.launch(b, ['-dedicated', '-dev', '1', '+maxplayers', '1', '+map', str(left[0][1]), '+exec', 'regress.cfg'], 60 + 40 * len(left), graphics=False)
            (b / f'{label}.log').write_text(text, encoding='utf-8')
            have = read(report.read_text(errors='replace')) if report.exists() else {}
            left = [l for l in left if not have.get(l[0], {}).get('done')]
            if left:
                broken.append((left[0][0], end))
                left = left[1:]
        return (read(report.read_text(errors='replace')) if report.exists() else {}), broken

    def all(self, label, jobs):
        """jobs: [(id, map, how, class, x, y, z)]"""
        while len(self.boxes) < min(self.workers, len(jobs)):
            self.boxes.append(self.box(len(self.boxes)))
        n = min(self.workers, len(jobs))
        out, broken = {}, []
        with cf.ThreadPoolExecutor(max(n, 1)) as pool:
            for some, bad in pool.map(lambda i: self.one(i, label, jobs[i::n]), range(n)):
                out.update(some)
                broken += bad
        for i, end in broken:
            print(f'  {label} {i}: the game stopped ({end})')
        return out


def compare(t, old, new, by_itself_old, by_itself_new):
    """what differs in every run. old, new: runs of this try"""
    if not all(r and r['found'] for r in old):
        return None
    if not all(r and r['found'] for r in new):
        return ['the object is not there']
    said = []
    end = max(max(r['events'].values(), default=0) for r in old + new) - 1       # in the last second it is a matter of luck
    always = {e for e in set.intersection(*[set(r['events']) for r in old]) - by_itself_old if old[0]['events'][e] < max(end, 38)}
    ever = set.union(*[set(r['events']) for r in new])
    for e in sorted(always - ever, key=lambda e: old[0]['events'][e]):
        said.append(f'missing after {old[0]["events"][e]:.1f} s: {" ".join(e)}')
    always = {e for e in set.intersection(*[set(r['events']) for r in new]) - by_itself_new if new[0]['events'][e] < max(end, 38)}
    ever = set.union(*[set(r['events']) for r in old]) | by_itself_old
    for e in sorted(always - ever, key=lambda e: new[0]['events'][e]):
        said.append(f'only in the mega map after {new[0]["events"][e]:.1f} s: {" ".join(e)}')
    for k in set.intersection(*[set(r['moved']) for r in old]):
        far = [r['moved'][k] for r in old]
        if k[1].startswith(('func_', 'momentary')) and np.abs(far[0] - far[1]).max() < 4:
            went = [r['moved'].get(k, np.zeros(3)) for r in new]
            if min(abs(np.linalg.norm(w) - np.linalg.norm(far[0])) for w in went) > 24:
                said.append(f'{k[0]} ({k[1]}) moves {went[0].round().tolist()} instead of {far[0].round().tolist()}')
    return said


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('name')
    ap.add_argument('areas', nargs='*')
    ap.add_argument('--only')
    ap.add_argument('--seconds', type=float, default=40)
    ap.add_argument('--workers', type=int, default=4)
    a = ap.parse_args()
    began = time.time()
    m = M.Map(a.name)
    areas = a.areas or list(m.layout['areas'])
    if a.only:
        areas = sorted({x.split(':')[0] for x in a.only.split(' ')})
    all_ = tries(m, areas)
    if a.only:
        wanted = {f'{p.split(":")[0]}:{i}' for p in a.only.split(' ') for i in p.split(':')[1].split(',')}
        all_ = [t for t in all_ if t[0] in wanted]
    print(f'{len(all_)} triggers, buttons and breakable things in {len(areas)} areas')
    games = Games(m, a.seconds, a.workers)
    start = [(f'{n}:0', m.layout['areas'][n].get('map', n), 'start', '-', 0, 0, 0) for n in areas]
    old_jobs = [(t[0], t[2], t[3], t[4], *t[6].round(2)) for t in all_] + start
    new_jobs = [(t[0], m.name, t[3], t[4], *t[5].round(2)) for t in all_]
    old = [games.all('old', old_jobs), games.all('old2', old_jobs)]
    print(f'originals done, {time.time() - began:.0f} s', flush=True)
    new = [games.all('new', new_jobs + [('start:1', m.name, 'start', '-', 0, 0, 0), ('start:2', m.name, 'start', '-', 0, 0, 0)])]
    itself = set.union(*[set(new[0].get(k, {'events': {}})['events']) for k in ('start:1', 'start:2')])

    def differences(t, runs):
        mine = set.union(*[set(o.get(f'{t[1]}:0', {'events': {}})['events']) for o in old])
        return compare(t, [o.get(t[0]) for o in old], [n.get(t[0]) for n in runs], mine, itself)

    first = [t for t in all_ if differences(t, new)]
    if first:
        ids = {t[0] for t in first}
        new.append(games.all('new2', [j for j in new_jobs if j[0] in ids]))
    lines, bad, quiet, unknown = [], 0, 0, 0
    for t in all_:
        again = t in first
        d = differences(t, new if again else new[:1])
        if d is None:
            unknown += 1
            lines.append(f'{t[0]} {t[4]} -> {t[7]} at {t[5].round().tolist()}: not found in the original')
        elif d:
            bad += 1
            lines.append(f'{t[0]} {t[4]} -> {t[7]} at {t[5].round().tolist()}:')
            lines += ['    ' + x for x in d[:12]]
        elif not old[0][t[0]]['events']:
            quiet += 1
    lines.append(f'{len(all_) - bad - unknown} of {len(all_)} do the same as in the original ({quiet} of them nothing), {bad} differ, {unknown} could not be compared, {time.time() - began:.0f} s')
    (m.out / 'scenes.txt').write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('\n'.join(lines))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
