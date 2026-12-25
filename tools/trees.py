"""Trees as objects of a map. See docs/trees.md.

    python tools/trees.py episode1 [...]      the trees that the renderer grows by itself on a joined map -> mapsrc/<map>/trees.json

    python tools/trees.py --library           the kinds of trees for the asset browser -> work/assets-library/trees

The list is needed once per map: from then on that list is the truth. tools/mega.py build puts a th_tree into the map for each line, and
the renderer draws exactly these. The list is by area and measured from the origin of the area, so that it goes along when an
area is moved. One line: kind, x, y, z, yaw, scale, height, seed, half of the width of the trunk (0: nobody gets there), its height.
"""
import json
import os
import struct
import sys
from collections import Counter
from pathlib import Path

import numpy as np
from PIL import Image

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


# --- the library of the asset browser ------------------------------------------------------------------------------------

LEAVES, BARK = 'nm_outside7b', 'nm_wood24'


def model(name):
    """a tree model as the renderer has it: triangles with their pictures"""
    data = M.RUNTIME / 'rt/data/vegetation'
    d = (data / f'models/{name}.alpha.vegm').read_bytes()
    count, box, at, parts = struct.unpack_from('<I', d, 8)[0], np.frombuffer(d, '<f4', 6, 12), 36, []
    for _ in range(count):
        texture = d[at:at + 64].split(b'\0')[0].decode()
        _, nv, ni = struct.unpack_from('<3I', d, at + 64)
        v = np.frombuffer(d, '<f4', nv * 8, at + 76).reshape(-1, 8)
        k = np.frombuffer(d, '<u4', ni, at + 76 + nv * 32).reshape(-1, 3)
        at += 76 + nv * 32 + ni * 4
        file = data / 'textures' / (Path(texture).name if texture.endswith('.png') else Path(texture).name + '.png')
        parts.append((np.asarray(Image.open(file).convert('RGBA'), float) if file.exists() else np.full((4, 4, 4), 120.), v[k]))
    return box.reshape(2, 3), parts


def photo(box, parts, size=96):
    """seen from the side: enough points on every triangle, the nearest wins"""
    big, q = size * 3, np.random.default_rng(1)
    middle, span = (box[0] + box[1]) / 2, max(box[1] - box[0]) * 1.06
    image, depth = np.zeros((big, big, 4)), np.full((big, big), 1e9)
    for picture, t in parts:
        p = t[:, :, :3]
        area = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) / 2 * (big / span) ** 2
        n = np.repeat(np.arange(len(p)), np.minimum(np.ceil(area * 3).astype(int) + 1, 4000))
        a, b = q.random(len(n)), q.random(len(n))
        a, b = np.where(a + b > 1, 1 - a, a), np.where(a + b > 1, 1 - b, b)
        v = t[n, 0] + (t[n, 1] - t[n, 0]) * a[:, None] + (t[n, 2] - t[n, 0]) * b[:, None]
        h, w = picture.shape[:2]
        color = picture[(v[:, 7] * h).astype(int) % h, (v[:, 6] * w).astype(int) % w].copy()
        color[:, :3] *= (.75 + .35 * np.abs(v[:, 3:6] @ (.6, .5, .6)))[:, None]
        x, y = ((v[:, 1] - middle[1]) / span * big + big / 2).astype(int), (big / 2 - (v[:, 2] - middle[2]) / span * big).astype(int)
        ok = (color[:, 3] > 127) & (x >= 0) & (x < big) & (y >= 0) & (y < big)
        x, y, z, color = x[ok], y[ok], -v[ok, 0], color[ok]
        order = np.argsort(-z)
        x, y, z, color = x[order], y[order], z[order], color[order]
        nearer = z <= depth[y, x]
        image[y[nearer], x[nearer]] = color[nearer]
        depth[y, x] = np.minimum(depth[y, x], z)
    image[..., 3] = np.where(image[..., 3] > 0, 255, 0)
    image[..., :3] = np.clip(image[..., :3] * 1.5, 0, 255)
    return Image.fromarray(image.astype(np.uint8)).resize((size, size), Image.LANCZOS)


def stand_in(tall, wide, pointed):
    """what one sees while it is moved with the mouse, until it is let go: a trunk and a crown of six sides"""
    def ring(r, z):
        a = np.radians(np.arange(6) * 60)
        return np.stack([np.cos(a) * r, np.sin(a) * r, np.full(6, z)], 1)
    rings = [(BARK, ring(tall * .02, 0), ring(tall * .02, tall * .3))]
    if pointed:
        rings += [(LEAVES, ring(wide * s, tall * lo), ring(1, tall * hi)) for s, lo, hi in ((1, .15, .55), (.75, .4, .8), (.5, .65, 1))]
    else:
        rings += [(LEAVES, ring(wide * .5, tall * .3), ring(wide, tall * .6)), (LEAVES, ring(wide, tall * .6), ring(wide * .4, tall))]
    faces = []
    for texture, a, b in rings:
        for i in range(6):
            j = (i + 1) % 6
            p = np.array([a[i], b[i], b[j], a[j]])
            n = np.cross(p[1] - p[0], p[2] - p[0])
            uv = np.array([(0, 1), (0, 0), (1, 0), (1, 1)], float)
            faces.append((texture, p, uv, n / max(np.linalg.norm(n), 1e-9)))
    return faces


def library():
    import assets
    kinds = {'conifer': (450, 140, True), 'broadleaf': (400, 150, False)}
    for file in sorted((M.RUNTIME / 'rt/data/vegetation/models').glob('*.alpha.vegm')):
        kinds[file.name.split('.')[0]] = None
    textures = assets.Textures()
    for bsp in ('they4', 'they14'):
        textures.add(assets.B.Bsp(M.RUNTIME / f'HungerRedux/maps/{bsp}.bsp'))
    (assets.LIBRARY / 'trees').mkdir(parents=True, exist_ok=True)
    for name, shape in kinds.items():
        box = None
        if not shape:
            box, parts = model(name)
            shape = float(box[1][2] - box[0][2]), float(np.abs(box[:, :2]).max()), name in ('pinetree', 'hessi_zypresse')
        tall, wide, pointed = shape
        keys = {'tree': name, 'tall': f'{tall:.0f}'}
        if tall > 150:
            keys['trunk'] = f'{max(round(tall * .03), 10)}'
        assets.write(assets.LIBRARY, f'trees/{name}', stand_in(tall, wide, pointed), {'class': 'th_tree', 'on': 'floor', 'solid': 0, 'keys': keys}, textures)
        if box is not None:
            photo(box, parts).save(assets.LIBRARY / f'trees/{name}.png')
        print(f'  trees/{name}: {tall:.0f} high, {wide * 2:.0f} wide')


if __name__ == '__main__':
    if '--library' in sys.argv:
        library()
    again = '--grown' in sys.argv          # work/maps/<map>/trees.txt is there already
    for name in [a for a in sys.argv[1:] if a[0] != '-']:
        m = M.Map(name)
        make(m, read(m.out / 'trees.txt') if again else grown(m))
