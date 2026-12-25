"""Takes furniture and other small things out of the walls of an original map, so that one can take hold of them in F10.

The original maps have no tables, only blocks that belong to the walls. A thing is what remains when the walls are taken apart along all
inner corners: where a table leg stands on the ground there is one, around the leg there is none. Small pieces that touch each other stay
together. The ground under a thing is closed, and the thing gets a bottom, so that both have no hole when it is moved.
Only numpy: `python tools/blender/things.py <map>` tries it with work/maps/<map>/facts.json and says what it finds.
"""
import re
from collections import defaultdict

import numpy as np

LARGEST = 224               # units, the longest side of a thing
NOT = re.compile(r'sky|^!|^\*|water|invisible|clip|trigger|forest|bkgd|tree', re.I)


def newell(p):
    n = np.cross(p, np.roll(p, -1, 0)).sum(0)
    l = np.linalg.norm(n)
    return n / l if l > 1e-9 else n


class Walls:
    """faces: [(corners, uv, material)]"""

    def __init__(self, faces, air=1):
        self.raw = faces
        q = np.round(np.concatenate([f[0] for f in faces]) * 8).astype(int)
        uq, u = np.unique(q, axis=0, return_inverse=True)
        self.P, u, at, self.F = uq / 8.0, u.ravel(), 0, []
        for f in faces:
            ids = u[at:at + len(f[0])].tolist()
            at += len(f[0])
            self.F.append([a for a, b in zip(ids, ids[1:] + ids[:1]) if a != b])
        # slivers without an area are left from the compiler of the original map, and only confuse the edges
        size = [np.linalg.norm(np.cross(self.P[f], np.roll(self.P[f], -1, 0)).sum(0)) / 2 if len(f) > 2 else 0 for f in self.F]
        self.F = [f if a > .3 else [] for f, a in zip(self.F, size)]
        self.N = np.array([newell(self.P[f]) if f else np.zeros(3) for f in self.F])
        self.air = air
        self.edges()

    def between(self, a, b):
        """corners of others on the edge a - b"""
        P, lo, hi = self.P, np.minimum(self.P[a], self.P[b]) // 64, np.maximum(self.P[a], self.P[b]) // 64
        if np.prod(hi - lo + 1) > 4000:
            c = np.arange(len(P))
        else:
            c = np.array([k for X in range(int(lo[0]), int(hi[0]) + 1) for Y in range(int(lo[1]), int(hi[1]) + 1)
                          for Z in range(int(lo[2]), int(hi[2]) + 1) for k in self.cells.get((X, Y, Z), ())], int)
        c = c[(c != a) & (c != b)]
        if not len(c):
            return []
        d = P[b] - P[a]
        L = np.linalg.norm(d)
        d = d / L
        r = P[c] - P[a]
        t = r @ d
        on = np.flatnonzero((np.linalg.norm(r - t[:, None] * d, axis=1) < .2) & (t > .2) & (t < L - .2))
        return c[on][np.argsort(t[on])].tolist()

    def edges(self):
        """self.near[face]: [(a, b, other face or None, angle of the solid there)] for all pieces of its edges"""
        self.cells, known, use = defaultdict(list), {}, defaultdict(list)
        for i, c in enumerate((self.P // 64).astype(int).tolist()):
            self.cells[tuple(c)].append(i)
        for k, f in enumerate(self.F):
            if len(f) < 3:
                continue
            for a, b in zip(f, f[1:] + f[:1]):
                key = (min(a, b), max(a, b))
                if key not in known:
                    known[key] = self.between(*key)
                s = [a, *(known[key] if a < b else known[key][::-1]), b]
                for c, d in zip(s, s[1:]):
                    use[(min(c, d), max(c, d))].append((k, 1 if c < d else -1))
        self.near = [[] for _ in self.F]
        for (a, b), who in use.items():
            E = self.P[b] - self.P[a]
            E = E / np.linalg.norm(E)
            x = np.cross(E, [1, 0, 0] if abs(E[0]) < .7 else [0, 1, 0])
            x /= np.linalg.norm(x)
            y = np.cross(E, x)
            turn = []
            for k, u in who:
                d = np.cross(self.N[k], E * u)
                turn.append(float(np.degrees(np.arctan2(d @ y, d @ x))))
            for i, (k, u) in enumerate(who):
                partner, angle = None, 0.
                if sum(v for _, v in who) == 0:
                    # around the edge, through the solid, to the next face
                    way = -self.air * u
                    best = min(((turn[j] - turn[i]) * way % 360 or 360., j) for j in range(len(who)) if j != i)
                    if who[best[1]][1] == -u:
                        partner, angle = who[best[1]][0], best[0]
                self.near[k].append((a, b, partner, angle) if u > 0 else (b, a, partner, angle))

    def things(self):
        """[[faces]], and why others were left out"""
        n, why = len(self.F), defaultdict(int)
        whole = list(range(n))

        def find(t, a):
            while t[a] != a:
                t[a] = t[t[a]]
                a = t[a]
            return a
        for k in range(n):
            for _, _, o, angle in self.near[k]:
                if o is not None and angle < 183:
                    whole[find(whole, k)] = find(whole, o)
        blobs = defaultdict(list)
        for k in range(n):
            if len(self.F[k]) > 2:
                blobs[find(whole, k)].append(k)
        lo, hi, small = {}, {}, set()
        for r, c in blobs.items():
            p = np.concatenate([self.P[self.F[k]] for k in c])
            lo[r], hi[r] = p.min(0), p.max(0)
            if (hi[r] - lo[r]).max() <= LARGEST:
                small.add(r)
        # one or two faces between inner corners: a piece of a wall, or a shelf in a corner. The shelf is made of something else
        for r in list(small):
            if len(np.unique(np.round(self.N[blobs[r]], 1), axis=0)) > 2:
                continue
            own = {self.raw[k][2] for k in blobs[r]}
            around = {self.raw[o][2] for k in blobs[r] for _, _, o, _ in self.near[k] if o is not None and find(whole, o) != r and find(whole, o) not in small}
            if own & around or not around:
                small.discard(r)
        self.blobs, group = blobs, {r: r for r in blobs}
        for r in sorted(small, key=lambda r: tuple(lo[r])):
            for k in blobs[r]:
                for _, _, o, _ in self.near[k]:
                    if o is None or find(whole, o) not in small:
                        continue
                    a, b = find(group, r), find(group, find(whole, o))
                    if a != b and (np.maximum(hi[a], hi[b]) - np.minimum(lo[a], lo[b])).max() <= LARGEST:
                        group[b] = a
                        lo[a], hi[a] = np.minimum(lo[a], lo[b]), np.maximum(hi[a], hi[b])
        out = defaultdict(list)
        for r in small:
            out[find(group, r)] += blobs[r]
        good = []
        for c in out.values():
            reason = 'texture' if any(NOT.search(self.raw[k][2]) for k in c) else None
            for way in (self.close, self.close_box):
                caps = reason or way(c)
                if isinstance(caps, list) and not self.closed(c, caps):
                    caps = 'would have a hole'
                if isinstance(caps, list):
                    good.append((c, caps))
                    break
            else:
                why[caps] += 1
        return good, dict(why)

    def close(self, thing):
        """[(face of the walls it leans on, corners)]: what closes the walls behind it. Or the reason why that does not work"""
        mine, by = set(thing), defaultdict(list)
        for k in thing:
            for a, b, o, _ in self.near[k]:
                if o is None:
                    return 'open edge'
                if o not in mine:
                    n = self.N[o]
                    by[(*np.round(n, 2).tolist(), round(float(n @ self.P[self.F[o][0]])))].append((a, b, o))
        if not by:
            return 'hangs in the air'
        ends = defaultdict(set)
        for p, es in by.items():
            for a, b, _ in es:
                ends[a].add(p)
                ends[b].add(p)
        caps = []
        for p, es in by.items():
            after = {}
            for a, b, o in es:
                if a in after:
                    return 'knot'
                after[a] = (b, o)
            starts = set(after) - {b for b, _ in after.values()}
            while after:
                a = next(iter(starts)) if starts else next(iter(after))
                starts.discard(a)
                way, first, face = [a], a, after[a][1]
                while way[-1] in after:
                    b = after.pop(way[-1])[0]
                    if b == first:
                        break
                    way.append(b)
                else:
                    b = None
                corners = [self.P[i] for i in way]
                if b != first:
                    # it goes on along another plane: the corner behind the thing, where all of them meet
                    A, Z = [ends[i] - {p} for i in (first, way[-1])]
                    if not A or not Z:
                        return 'open end'
                    if not A & Z:
                        qs = [p, next(iter(Z)), next(iter(A))]
                        M = np.array([q[:3] for q in qs])
                        if abs(np.linalg.det(M)) < .05:
                            return 'corner'
                        full = [float(self.N[by[q][0][2]] @ self.P[self.F[by[q][0][2]][0]]) for q in qs]
                        M = np.array([self.N[by[q][0][2]] for q in qs])
                        x = np.linalg.solve(M, full)
                        own = np.concatenate([self.P[self.F[k]] for k in thing])
                        if (x < own.min(0) - 1).any() or (x > own.max(0) + 1).any():
                            return 'corner'
                        corners.append(x)
                corners = np.array(corners)
                if len(corners) < 3 or np.linalg.norm(np.cross(corners, np.roll(corners, -1, 0)).sum(0)) < 1:
                    return 'flat'
                if newell(corners) @ self.N[face] < .9:
                    return 'around something'       # the walls stand on the thing, or go through it
                caps.append((face, corners))
        return caps

    def close_box(self, thing):
        """the same for something without inner corners: what its own planes and those of the walls behind it leave over"""
        mine, by = set(thing), {}
        own = np.concatenate([self.P[self.F[k]] for k in thing])
        for k in thing:
            if ((own - self.P[self.F[k][0]]) @ self.N[k] > .3).any():
                return 'not a box'
            for _, _, o, _ in self.near[k]:
                if o is None:
                    return 'open edge'
                if o not in mine:
                    by.setdefault((*np.round(self.N[o], 2).tolist(), round(float(self.N[o] @ self.P[self.F[o][0]]))), o)
        planes = [(self.N[k], float(self.N[k] @ self.P[self.F[k][0]])) for k in thing] + [(-self.N[o], -float(self.N[o] @ self.P[self.F[o][0]])) for o in by.values()]
        caps = []
        for o in by.values():
            n, d = self.N[o], float(self.N[o] @ self.P[self.F[o][0]])
            x = np.cross(n, [1, 0, 0] if abs(n[0]) < .7 else [0, 1, 0])
            x /= np.linalg.norm(x)
            y, at = np.cross(n, x), own.mean(0) - n * float(n @ own.mean(0) - d)
            p = np.array([at + x * a * 999 + y * b * 999 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
            for m, e in planes:
                if abs(m @ n) > .999 or not len(p):
                    continue
                t, q = p @ m - e, []
                for i in range(len(p)):
                    j = (i + 1) % len(p)
                    if t[i] <= .01:
                        q.append(p[i])
                    if (t[i] < -.01 and t[j] > .01) or (t[i] > .01 and t[j] < -.01):
                        q.append(p[i] + (p[j] - p[i]) * t[i] / (t[i] - t[j]))
                p = np.array(q)
            if len(p) > 2 and np.abs(p - at).max() < 900 and np.linalg.norm(np.cross(p, np.roll(p, -1, 0)).sum(0)) > 1:
                caps.append((o, p))
        return caps or 'no caps'

    def closed(self, thing, caps):
        faces = [self.raw[k] for k in thing] + [(p[::-1], np.zeros((len(p), 2)), '') for _, p in caps]
        return not any(e[2] is None for f in Walls(faces).near for e in f)

    def surface(self, face, points):
        """the picture of a face, continued to other points of its plane"""
        p, uv, _ = self.raw[face]
        M = np.column_stack([p, np.ones(len(p))])
        return np.column_stack([points, np.ones(len(points))]) @ np.linalg.lstsq(M, uv, rcond=None)[0]

    def split(self):
        """(faces of the walls, [(faces of a thing)], reasons)"""
        good, why = self.things()
        gone, walls, out = set(), [], []
        for c, caps in good:
            gone |= set(c)
            faces, mats = [self.raw[k] for k in c], defaultdict(float)
            for p, _, m in faces:
                mats[m] += float(np.linalg.norm(np.cross(p, np.roll(p, -1, 0)).sum(0)))
            mat = max(mats, key=mats.get)
            for face, corners in caps:
                walls.append((corners, self.surface(face, corners), self.raw[face][2]))
                axes = [i for i in range(3) if i != int(np.argmax(np.abs(self.N[face])))]
                faces.append((corners[::-1], corners[::-1][:, axes] / 64, mat))
            out.append((faces, mat))
        return [f for k, f in enumerate(self.raw) if k not in gone and self.F[k]] + walls, out, why


if __name__ == '__main__':
    import json
    import sys
    from pathlib import Path
    for x in json.load(open(Path(__file__).resolve().parents[3] / f'maps/{sys.argv[1]}/facts.json')):
        if 'f' in x and x['name'].endswith(' walls') and 'invisible' not in x['name']:
            V = np.array(x['v'], float)
            W = Walls([(V[f], np.zeros((len(f), 2)), m) for f, m in zip(x['f'], x['m'])])
            walls, out, why = W.split()
            again = [e for f in Walls(walls).near for e in f if e[2] is None]
            was = [e for f in W.near for e in f if e[2] is None]
            bad = sum(any(e[2] is None for f in Walls([*fs]).near for e in f) for fs, _ in out)
            sizes = sorted(float(np.ptp(np.concatenate([f[0] for f in fs]), axis=0).max()) for fs, _ in out)
            print(x['name'], 'air', W.air, len(x['f']), 'faces,', len(out), 'things,', 'sizes', [round(s) for s in sizes[::max(1, len(sizes) // 6)]], why, 'open edges', len(was), '->', len(again), 'things with holes', bad)
