"""Finds walls of one original map that stand inside the rooms of another, in a joined map.

    python tools/map_overlap.py <layout.json> <dump.json>

The layout says where each original map lies and which boxes it gave up:
    {"areas": {"they4": {"offset": [x, y, z], "gives": [[[x, y, z], [x, y, z]], ...]}, ...}}
"changed" lists boxes in the same way, where rooms of this map were reshaped by hand: only the second check looks there.
The dump has the faces of the project (tools/blender/dump.py). What is a room and what is rock is asked from the original .bsp
files, so rooms that were built or moved by hand are not known there. The same goes for the sky, which is as solid as a wall. The second check needs no original: it finds the lines where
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
        box = np.frombuffer(d, '<f4', 6, at[14][0]).astype(float)
        self.low, self.high = box[:3] + self.offset - 1, box[3:] + self.offset + 1

    def open(self, points):
        """In a room (or under the sky, or in water) and not in rock"""
        q, at = points - self.offset, np.zeros(len(points), int)
        while (at >= 0).any():
            k = np.where(at >= 0)[0]
            a = at[k]
            at[k] = self.child[a, ((q[k] * self.n[a]).sum(1) - self.d[a] < 0).astype(int)]
        return ~np.isin(self.contents[-at - 1], (-2, -6))


class Reach:
    """Where somebody can walk, jump and fall to in an original map, from all the things that stand in it"""
    GRID, TALL = 16, 32

    def __init__(self, path, offset):
        d = Path(path).read_bytes()
        at = [struct.unpack_from('<ii', d, 4 + 8 * k) for k in range(15)]
        planes = np.frombuffer(d, [('n', '<3f4'), ('d', '<f4'), ('t', '<i4')], at[1][1] // 20, at[1][0])
        clip = np.frombuffer(d, [('p', '<i4'), ('c', '<2i2')], at[9][1] // 8, at[9][0])
        self.head = struct.unpack_from('<4i', d, at[14][0] + 36)[1]
        self.n, self.d = planes['n'][clip['p']].astype(float), planes['d'][clip['p']].astype(float)
        self.child, self.offset = clip['c'].astype(int), np.array(offset, float)
        self.low = np.frombuffer(d, '<f4', 3, at[14][0])[2]
        text = d[at[0][0]:at[0][0] + at[0][1]].decode('latin1')
        starts = []
        for e in text.split('}'):
            name = e.split('"classname" "')[1].split('"')[0] if '"classname" "' in e else ''
            if '"origin" "' in e and name.startswith(('info_node', 'info_player', 'monster', 'weapon', 'item', 'ammo')) and name != 'info_node_air':
                starts.append(e.split('"origin" "')[1].split('"')[0].split())
        self.spots = self.flood(np.array([s for s in starts if len(s) == 3], float).reshape(-1, 3))

    def solid(self, p):
        at = np.full(len(p), self.head)
        while (at >= 0).any():
            k = np.where(at >= 0)[0]
            a = at[k]
            at[k] = self.child[a, ((p[k] * self.n[a]).sum(1) - self.d[a] < 0).astype(int)]
        return at == -2

    def fall(self, p):
        p, falling = p.copy(), np.ones(len(p), bool)
        for step in [16] * 260:
            k = np.where(falling)[0]
            if not len(k):
                break
            q = p[k] - (0, 0, step)
            hit = self.solid(q) | (q[:, 2] < self.low - 64)
            p[k[~hit]] = q[~hit]
            falling[k[hit]] = False
        return p[~falling]

    def flood(self, p):
        p[:, :2] = np.round(p[:, :2] / self.GRID) * self.GRID
        p = np.concatenate([p + (0, 0, h) for h in (2, 20, 37)])
        p, seen, out = self.fall(p[~self.solid(p)]), set(), []
        while len(p):
            keys = np.concatenate([p[:, :2] / self.GRID, np.floor(p[:, 2:] / self.TALL)], 1).round().astype(int)
            new = []
            for i, k in enumerate(map(tuple, keys)):
                if k not in seen:
                    seen.add(k)
                    new.append(i)
            p = p[new]
            out.append(p)
            around = np.concatenate([p + (x, y, 0) for x, y in ((self.GRID, 0), (-self.GRID, 0), (0, self.GRID), (0, -self.GRID))]) if len(p) else p
            got = []
            for up in (0, 18, 45):
                if len(around):
                    blocked = self.solid(around + (0, 0, up))
                    got.append(around[~blocked] + (0, 0, up))
                    around = around[blocked]
            p = self.fall(np.concatenate(got)) if got else np.zeros((0, 3))
        return np.concatenate(out) if out else np.zeros((0, 3))

    def near(self, points):
        """Which of these places does somebody touch who walks there"""
        size, out = np.array([32., 32., 40.]), np.zeros(len(points), bool)
        if not len(self.spots) or not len(points):
            return out
        key = lambda c: ((c[:, 0] + 4096) * 8192 + c[:, 1] + 4096) * 8192 + c[:, 2] + 4096
        cells = np.floor(self.spots / size).astype(np.int64)
        order = np.argsort(key(cells), kind='stable')
        spots, keys = self.spots[order], key(cells)[order]
        q = points - self.offset
        home = np.floor(q / size).astype(np.int64)
        for x in (-1, 0, 1):
            for y in (-1, 0, 1):
                for z in (-1, 0, 1):
                    k = key(home + (x, y, z))
                    at, end = np.searchsorted(keys, k), np.searchsorted(keys, k, 'right')
                    while True:
                        i = np.where((at < end) & ~out)[0]
                        if not len(i):
                            break
                        d = np.abs(spots[at[i]] - q[i])
                        out[i] |= (d[:, 0] < 26) & (d[:, 1] < 26) & (d[:, 2] < 40)
                        at[i] += 1
        return out


def samples(v, faces, step=STEP):
    """Points on all faces, and the face of each"""
    out, who = [], []
    for number, f in enumerate(faces):
        for i in range(1, len(f) - 1):
            a, b, c = v[f[0]], v[f[i]], v[f[i + 1]]
            n = int(np.ceil(max(np.linalg.norm(b - a), np.linalg.norm(c - a), np.linalg.norm(c - b)) / step)) + 1
            s, t = np.meshgrid(np.arange(n) + .33, np.arange(n) + .33)
            s, t = s.ravel() / n, t.ravel() / n
            k = s + t < 1
            out.append(a + s[k, None] * (b - a) + t[k, None] * (c - a))
            who += [number] * int(k.sum())
    return (np.concatenate(out) if out else np.zeros((0, 3))), np.array(who, int)


def sky_in_the_way(dump, areas, files, trees, known):
    """The sky of one map is as solid as a wall, and so are the barriers that nobody sees. Where they stand in the open of
    another map, and somebody can walk there, he runs into nothing"""
    found, reach = 0, {}
    for e in dump:
        if 'v' not in e or e['root'] not in areas or e['keys'].get('classname', '').startswith('trigger'):
            continue
        p, _ = samples(np.array(e['v'], float).reshape(-1, 3), [f for f, m in zip(e['f'], e['m']) if m in ('sky', 'clip')], 24.)
        for other, tree in trees.items():
            if other == e['root'] or not len(p):
                continue
            q = p[((p > tree.low) & (p < tree.high)).all(1)]
            for lo, hi, *_ in [*areas[other].get('gives', ()), *areas[other].get('changed', ())]:
                q = q[~((q > np.array(lo, float) - DEEP) & (q < np.array(hi, float) + DEEP)).all(1)]
            for a in range(3):
                for s in (-DEEP, DEEP):
                    move = np.zeros(3)
                    move[a] = s
                    q = q[tree.open(q + move)] if len(q) else q
            if not len(q):
                continue
            if other not in reach:
                reach[other] = Reach(files[other], areas[other]['offset'])
            q = q[reach[other].near(q)]
            for g in groups(q):
                if len(g) > 4 and not known(q[g]):
                    found += 1
                    print(f'SKY OR BARRIER of {e["root"]} stands in {other}: {q[g].min(0).round().astype(int).tolist()} to {q[g].max(0).round().astype(int).tolist()}, {len(g)} points')
    return found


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
    files = {n: maps / f'{a.get("map", n)}.bsp' for n, a in areas.items()}
    trees = {n: Tree(files[n], a['offset']) for n, a in areas.items()}
    for e in dump:
        name = e['keys'].get('classname', '')
        if 'v' not in e or name.startswith(('trigger', 'func_water', 'func_ladder', 'func_illusionary')) or e['root'] not in areas:
            continue
        faces = [f for f, m in zip(e['f'], e['m']) if m not in ('sky', 'clip', 'trigger', 'null') and not m.startswith(('!', 'aaatrigger'))]
        p, _ = samples(np.array(e['v'], float).reshape(-1, 3), faces)
        for other, tree in trees.items():
            if other == e['root'] or not len(p):
                continue
            inside = ((p > tree.low) & (p < tree.high)).all(1)
            for a in range(3):
                for s in (-DEEP, DEEP):
                    k = np.where(inside)[0]
                    q = p[k]
                    q[:, a] += s
                    inside[k] = tree.open(q)
            for lo, hi, *_ in [*areas[other].get('gives', ()), *areas[other].get('changed', ())]:
                inside &= ~((p > np.array(lo, float) - DEEP) & (p < np.array(hi, float) + DEEP)).all(1)
            for g in groups(p[inside]):
                if len(g) > 2:
                    q = p[inside][g]
                    if known(q):
                        continue
                    found += 1
                    print(f'{e["name"]} of {e["root"]} stands in {other}: {q.min(0).round().astype(int).tolist()} to {q.max(0).round().astype(int).tolist()}, {len(g)} points')
    found += sky_in_the_way(dump, areas, files, trees, known)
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
