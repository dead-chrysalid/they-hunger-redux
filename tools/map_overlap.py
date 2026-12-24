"""Finds walls of one original map that stand inside the rooms of another, in a joined map.

    python tools/map_overlap.py <layout.json> <dump.json>

The layout says where each original map lies and which boxes it gave up:
    {"areas": {"they4": {"offset": [x, y, z], "gives": [[[x, y, z], [x, y, z]], ...]}, ...}}
"changed" lists boxes in the same way, where rooms of this map were reshaped by hand: only the second check looks there.
The dump has the faces of the project (tools/blender/dump.py). What is a room and what is rock is asked from the original .bsp
files, so rooms that were built or moved by hand are not known there. The second check needs no original: it finds the lines where
walls of two maps cut through each other as they are now.
"""
import json, struct, sys
from pathlib import Path
import numpy as np

STEP, DEEP = 12., 3.            # distance of the test points on a face; how far inside of a room counts


class Tree:
    def __init__(self, path, offset):
        d = Path(path).read_bytes()
        at = [struct.unpack_from('<ii', d, 4 + 8 * k) for k in range(15)]
        planes = np.frombuffer(d, [('n', '<3f4'), ('d', '<f4'), ('t', '<i4')], at[1][1] // 20, at[1][0])
        nodes = np.frombuffer(d, [('p', '<i4'), ('c', '<2i2'), ('x', '<8u2')], at[5][1] // 24, at[5][0])
        leafs = np.frombuffer(d, [('c', '<i4'), ('x', 'V24')], at[10][1] // 28, at[10][0])
        self.n, self.d = planes['n'][nodes['p']].astype(float), planes['d'][nodes['p']].astype(float)
        self.child, self.contents, self.offset = nodes['c'].astype(int), leafs['c'].astype(int), np.array(offset, float)

    def open(self, points):
        """In a room (or under the sky, or in water) and not in rock"""
        q, at = points - self.offset, np.zeros(len(points), int)
        while (at >= 0).any():
            k = np.where(at >= 0)[0]
            a = at[k]
            at[k] = self.child[a, ((q[k] * self.n[a]).sum(1) - self.d[a] < 0).astype(int)]
        return ~np.isin(self.contents[-at - 1], (-2, -6))


def samples(v, faces):
    """Points on all faces, and the face of each"""
    out, who = [], []
    for number, f in enumerate(faces):
        for i in range(1, len(f) - 1):
            a, b, c = v[f[0]], v[f[i]], v[f[i + 1]]
            n = int(np.ceil(max(np.linalg.norm(b - a), np.linalg.norm(c - a), np.linalg.norm(c - b)) / STEP)) + 1
            s, t = np.meshgrid(np.arange(n) + .33, np.arange(n) + .33)
            s, t = s.ravel() / n, t.ravel() / n
            k = s + t < 1
            out.append(a + s[k, None] * (b - a) + t[k, None] * (c - a))
            who += [number] * int(k.sum())
    return (np.concatenate(out) if out else np.zeros((0, 3))), np.array(who, int)


def groups(p, size=64):
    """Points that are close to each other, as boxes"""
    cells = {}
    for i, k in enumerate(map(tuple, np.floor(p / size).astype(int))):
        cells.setdefault(k, []).append(i)
    r = []
    while cells:
        todo, got = [next(iter(cells))], []
        while todo:
            k = todo.pop()
            if k in cells:
                got += cells.pop(k)
                todo += [(k[0] + x, k[1] + y, k[2] + z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1)]
        r.append(np.array(got))
    return sorted(r, key=len, reverse=True)


def crossings(tris, edges, size=128.):
    """Places where an edge of one map goes through a wall of another. Touching does not count"""
    cells = {}
    lo, hi = np.floor(tris.min(1) / size).astype(int), np.floor(tris.max(1) / size).astype(int)
    for i, (a, b) in enumerate(zip(lo, hi)):
        for x in range(a[0], b[0] + 1):
            for y in range(a[1], b[1] + 1):
                for z in range(a[2], b[2] + 1):
                    cells.setdefault((x, y, z), []).append(i)
    found, lo, hi = [], np.floor(edges.min(1) / size).astype(int), np.floor(edges.max(1) / size).astype(int)
    for (p, q), a, b in zip(edges, lo, hi):
        near = {i for x in range(a[0], b[0] + 1) for y in range(a[1], b[1] + 1) for z in range(a[2], b[2] + 1) for i in cells.get((x, y, z), ())}
        length = np.linalg.norm(q - p)
        if not near or length < 2:
            continue
        t = tris[list(near)]
        u, v, d = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0], q - p
        n = np.cross(u, v)
        flat = n @ d
        area = (n * n).sum(1)
        ok = (np.abs(flat) > 1e-6 * length * np.sqrt(area)) & (area > 1)
        if not ok.any():
            continue
        t, u, v, n, flat, area = t[ok], u[ok], v[ok], n[ok], flat[ok], area[ok]
        s = ((t[:, 0] - p) * n).sum(1) / flat
        w = p + s[:, None] * d - t[:, 0]
        b1, b2 = (np.cross(w, v) * n).sum(1) / area, (np.cross(u, w) * n).sum(1) / area
        inside = (s * length > 1) & (s * length < length - 1) & (b1 > .01) & (b2 > .01) & (b1 + b2 < .99)
        found += (t[inside, 0] + w[inside]).tolist()
    return np.array(found).reshape(-1, 3)


def main(layout, dump, maps='../mesh-maps/HungerRedux/maps'):
    layout, dump = json.loads(Path(layout).read_text(encoding='utf-8')), json.loads(Path(dump).read_text(encoding='utf-8'))
    maps, areas, found = Path(maps), layout['areas'], 0
    for a in areas.values():        # null: endless
        for key in ('gives', 'changed'):
            a[key] = [([-1e6 if v is None else v for v in b[0]], [1e6 if v is None else v for v in b[1]], *b[2:]) for b in a.get(key, ())]
    fine = [(np.array(lo) - 1, np.array(hi) + 1) for lo, hi, *_ in layout.get('fine', ())]      # looked at, and good as it is
    known = lambda q: any((q >= lo).all() and (q <= hi).all() for lo, hi in fine)
    trees = {n: Tree(maps / f'{a.get("map", n)}.bsp', a['offset']) for n, a in areas.items()}
    for e in dump:
        name = e['keys'].get('classname', '')
        if 'v' not in e or name.startswith(('trigger', 'func_water', 'func_ladder', 'func_illusionary')) or e['root'] not in areas:
            continue
        faces = [f for f, m in zip(e['f'], e['m']) if m not in ('sky', 'clip', 'trigger', 'null') and not m.startswith(('!', 'aaatrigger'))]
        p, _ = samples(np.array(e['v'], float).reshape(-1, 3), faces)
        for other, tree in trees.items():
            if other == e['root'] or not len(p):
                continue
            inside = np.ones(len(p), bool)
            for a in range(3):
                for s in (-DEEP, DEEP):
                    q = p.copy()
                    q[:, a] += s
                    inside &= tree.open(q)
            for lo, hi, *_ in [*areas[other].get('gives', ()), *areas[other].get('changed', ())]:
                inside &= ~((p > np.array(lo, float) - DEEP) & (p < np.array(hi, float) + DEEP)).all(1)
            for g in groups(p[inside]):
                if len(g) > 2:
                    q = p[inside][g]
                    if known(q):
                        continue
                    found += 1
                    print(f'{e["name"]} of {e["root"]} stands in {other}: {q.min(0).round().astype(int).tolist()} to {q.max(0).round().astype(int).tolist()}, {len(g)} points')
    solid = {}
    for e in dump:
        if 'v' in e and e['root'] in areas and not e['keys'].get('classname', '').startswith(('trigger', 'func_water', 'func_ladder', 'func_illusionary')):
            v = np.array(e['v'], float).reshape(-1, 3)
            T, E = solid.setdefault(e['root'], ([], []))
            for f, m in zip(e['f'], e['m']):
                if m not in ('sky', 'clip', 'trigger', 'null') and not m.startswith(('!', 'aaatrigger')):
                    T += [v[[f[0], f[i], f[i + 1]]] for i in range(1, len(f) - 1)]
                    E += [v[[a, b]] for a, b in zip(f, f[1:] + f[:1])]
    for a in solid:
        for b in solid:
            if a != b:
                q = crossings(np.array(solid[a][0]), np.array(solid[b][1]))
                for g in groups(q) if len(q) else ():
                    if known(q[g]):
                        continue
                    found += 1
                    print(f'CUT: {b} goes through a wall of {a}: {q[g].min(0).round().astype(int).tolist()} to {q[g].max(0).round().astype(int).tolist()}, {len(g)} edges')
    print(found, 'places' if found else 'nothing stands in the way')
    return found


if __name__ == '__main__':
    sys.exit(bool(main(*sys.argv[1:3])))
