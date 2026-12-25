"""Trees as objects of a map. See docs/trees.md.

    python tools/trees.py episode1 [...]      the trees that the renderer grows by itself on a joined map -> mapsrc/<map>/trees.json

Needed once per map: from then on that list is the truth. tools/mega.py build puts a th_tree into the map for each line, and
the renderer draws exactly these. The list is by area and measured from the origin of the area, so that it goes along when an
area is moved. One line: kind, x, y, z, yaw, scale, height, seed, half of the width of the trunk (0: nobody gets there), its height.
"""
import json
import os
import re
import sys
from collections import Counter
from pathlib import Path

import numpy as np

import mega as M

TRUNKS = {'cycler_tree': (14, 80), 'cycler_tree_large': (20, 100)}      # sdk/dlls/h_cycler.cpp


def grown(m):
    """what the renderer grows: rows of map, kind, x, y, z, yaw, scale, height, seed, mover, width, height"""
    file = m.out / 'trees.txt'
    file.unlink(missing_ok=True)
    os.environ['RTGL1_TREES_DUMP'] = str(file.resolve())
    M.run(m, 'trees', ['@wait 5'], size=(320, 180))
    del os.environ['RTGL1_TREES_DUMP']
    return read(file)


def read(file):
    rows = [l.split() for l in file.read_text().splitlines()]
    return [(r[0], r[1], *map(float, r[2:8]), int(r[8]), int(r[9]), *map(float, r[10:12])) for r in rows]


def make(m, rows):
    areas = {a.get('map', n): (n, np.array(a['offset'], float)) for n, a in m.layout['areas'].items()}
    facts = json.loads((m.out / 'facts.json').read_text())
    old = [(e['keys'], np.array(e['at'], float)) for e in facts if (e.get('keys') or {}).get('classname') in TRUNKS]
    scenes = M.RUNTIME / 'rt/scenes'
    own = scenes / m.name / f'{m.name}.trees.json'          # somebody edited the trees of the joined map in F10
    own = json.loads(own.read_text(encoding='utf-8')) if own.exists() else {}
    if own.get('trees') and not own.get('more'):
        models = [r for r in rows if r[1] != 'conifer']
        rows = [r for r in rows if r[1] == 'conifer']
        for t in own['trees']:
            like = min(models, key=lambda r: np.linalg.norm(np.array(r[2:5]) - t['p']))
            rows.append((like[0], t['model'], *t['p'], t.get('yaw', 0), t.get('scale', 1), t['h'], 0, -1, t['r'], t['h']))
        print(f'  {len(own["trees"])} trees as they were edited in F10')
    out, solid = {}, 0
    for name, kind, x, y, z, yaw, scale, tall, seed, mover, r, h in rows:
        area, offset = areas[name]
        if kind != 'conifer' and not own.get('trees') and not (scenes / name / f'{name}.trees.json').exists():
            # it stands at a tree entity, and that was the obstacle
            near = [(np.linalg.norm(at[:2] - (x, y)), k) for k, at in old]
            away, keys = min(near, key=lambda n: n[0]) if near else (1e9, {})
            r, h = TRUNKS[keys['classname']] if away < 40 else (0, 0)
            if away < 40 and keys.get('hull_max'):
                r, h = float(keys['hull_max'].split()[0]), float(keys['hull_max'].split()[2])
        solid += r > 0
        p = np.array((x, y, z)) - offset
        out.setdefault(area, []).append([kind, *(round(float(v), 2) for v in p), round(yaw, 1), round(scale, 4), round(tall, 1), seed, round(r, 1), round(h)])
    for area in out:
        out[area].sort(key=lambda t: (t[0] == 'conifer', t[1], t[2]))
    lines = [f' {json.dumps(a)}: [\n' + ',\n'.join('  ' + json.dumps(t) for t in out[a]) + '\n ]' for a in m.layout['areas'] if a in out]
    (m.source / 'trees.json').write_text('{\n' + ',\n'.join(lines) + '\n}\n', encoding='utf-8')
    print(f'{m.name}: {sum(map(len, out.values()))} trees, {solid} with a trunk;', dict(Counter(t[0] for a in out.values() for t in a)))


if __name__ == '__main__':
    again = '--grown' in sys.argv          # work/maps/<map>/trees.txt is there already
    for name in [a for a in sys.argv[1:] if a[0] != '-']:
        m = M.Map(name)
        make(m, read(m.out / 'trees.txt') if again else grown(m))
