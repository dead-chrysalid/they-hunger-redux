"""Joins areas of a Blender map project along lines that are chosen by hand, and builds what connects them. Runs in Blender,
used by join_areas.py and by the scripts of a layout. Lengths and places are those of the game.

Each area gives up some boxes to its neighbour. Walls are cut exactly there. Where an area is open towards a box it gave
up and nobody continues it, the gap is closed.
"""
import json, os, re
import bpy, numpy as np
from mathutils import Vector
from mathutils.geometry import delaunay_2d_cdt, tessellate_polygon
K = 1 / .0254
INF = 1e5
MAPS = 'maps'              # the folder with the original .bsp files, set by join_areas.py
AT = {}                     # area: (original map, where it lies)
OB = bpy.data.objects
G = lambda v: np.stack([-v[..., 1], v[..., 0], v[..., 2]], -1) * K      # blender -> game
B = lambda v: np.stack([np.asarray(v)[..., 1], -np.asarray(v)[..., 0], np.asarray(v)[..., 2]], -1) / K
say = lambda *a: print('L', *a, flush=True)


def root(o):
    while o.parent: o = o.parent
    return o.name


def verts(o):
    a = np.empty(len(o.data.vertices) * 3); o.data.vertices.foreach_get('co', a)
    M = np.array(o.matrix_world); return G(a.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3])


class Poly:
    __slots__ = ('p', 'uv', 'mat')
    def __init__(self, p, uv, mat): self.p, self.uv, self.mat = p, uv, mat
    @property
    def n(self):
        q = self.p; s = np.cross(q, np.roll(q, -1, 0)).sum(0); l = np.linalg.norm(s); return s / l if l > 1e-9 else s


def read(o):
    V = verts(o); uv = o.data.uv_layers.active; r = []
    for f in o.data.polygons:
        r.append(Poly(V[list(f.vertices)], np.array([uv.data[i].uv[:] for i in f.loop_indices]) if uv else np.zeros((len(f.vertices), 2)), o.data.materials[f.material_index].name))
    return r


def write(o, polys):
    """the same object with other faces"""
    mats, index, V, F, U, M = [], {}, [], [], [], []
    inv = np.array(o.matrix_world.inverted())
    for q in polys:
        ids = []
        for p, u in zip(q.p, q.uv):
            k = tuple(np.round(p * 50).astype(int))
            if k not in index: index[k] = len(V); V.append(p)
            if not ids or ids[-1][0] != index[k]: ids.append((index[k], u))
        if len(ids) > 1 and ids[0][0] == ids[-1][0]: ids.pop()
        if len({i for i, _ in ids}) < 3 or len({i for i, _ in ids}) != len(ids): continue
        if q.mat not in mats: mats.append(q.mat)
        F.append([i for i, _ in ids]); U += [u for _, u in ids]; M.append(mats.index(q.mat))
    v = B(np.array(V, float).reshape(-1, 3)); v = v @ inv[:3, :3].T + inv[:3, 3]
    m = bpy.data.meshes.new(o.data.name); m.from_pydata(v.tolist(), [], F)
    for x in mats: m.materials.append(bpy.data.materials[x])
    m.uv_layers.new(name='UVMap').data.foreach_set('uv', np.array(U, float).ravel()); m.polygons.foreach_set('material_index', M); m.update()
    o.data = m


def split(q, axis, at):
    """(below, above) a plane"""
    return split_by(q, q.p[:, axis] - at)


def split_by(q, s):
    """(behind, before) a plane, s: how far each corner is before it"""
    if s.max() <= 1e-3: return q, None
    if s.min() >= -1e-3: return None, q
    out = ([], [])
    for i in range(len(s)):
        j = (i + 1) % len(s); a = (q.p[i], q.uv[i])
        if s[i] <= 1e-3: out[0].append(a)
        if s[i] >= -1e-3: out[1].append(a)
        if (s[i] < -1e-3 and s[j] > 1e-3) or (s[i] > 1e-3 and s[j] < -1e-3):
            t = s[i] / (s[i] - s[j]); c = (q.p[i] + (q.p[j] - q.p[i]) * t, q.uv[i] + (q.uv[j] - q.uv[i]) * t); out[0].append(c); out[1].append(c)
    return [Poly(np.array([x for x, _ in o]), np.array([u for _, u in o]), q.mat) if len(o) > 2 else None for o in out]


def without(q, box):
    """What is left of a face without the box. The side it looks at decides when it lies in the border"""
    lo, hi = box; e = q.p.mean(0) * 0 + q.n * .05
    if (q.p.max(0) + e <= lo + .02).any() or (q.p.min(0) + e >= hi - .02).any(): return [q]
    left, rest = [], q
    for ax in range(3):
        if np.ptp(q.p[:, ax]) < 1e-3: continue        # flat here: tested above
        for at, side in ((lo[ax], 0), (hi[ax], 1)):
            if rest is None: break
            a, b = split(rest, ax, at); out, rest = (a, b) if side == 0 else (b, a)
            if out is not None: left.append(out)
    return left if rest is not None else [q]


def pieces(q, area):
    """A face divided along the walls of the rooms of an original map: each piece is in one of them or in the rock"""
    area.air(np.zeros((1, 3)))
    n, dist, child, _ = area.tree; at = AT[area.name][1]

    def divide(f, k):
        out, todo = [], [(f, k)]
        while todo:
            f, k = todo.pop()
            while k >= 0:
                s = (f.p - at) @ n[k] - dist[k]
                if abs(s).max() < .05:                # lies in the plane: what is before it and what is behind it count
                    todo += [(g, child[k][1]) for g in divide(f, child[k][0])]; f = None; break
                back, front = split_by(f, s)
                if front is None: f, k = back, child[k][1]
                elif back is None: f, k = front, child[k][0]
                else: todo.append((back, child[k][1])); f, k = front, child[k][0]
            if f is not None: out.append(f)
        return out
    return [f for f in divide(q, 0) if np.linalg.norm(np.cross(f.p, np.roll(f.p, -1, 0)).sum(0)) > .5]


def open_sky(areas, changed={}):
    """The sky of an area, and what nobody sees but nobody gets through, is as solid as a wall. Where it stands in the open of
    a neighbour and somebody who walks there would run into it, it goes, as far as it is in the open there"""
    import map_overlap as O
    reach = {}
    for A in areas:
        hidden = OB.get(A.name + ' invisible walls')
        for kind, faces in (('sky', [q for q in A.kept if q.mat == 'sky']), ('barrier', read(hidden) if hidden else [])):
            faces = [q for q in faces if np.linalg.norm(np.cross(q.p, np.roll(q.p, -1, 0)).sum(0)) > .02]     # some are only a line
            for C in areas:
                if C is A or not faces: continue
                C.air(np.zeros((1, 3)))
                P, who = [], []
                for i, q in enumerate(faces):
                    p, _ = O.samples(q.p, [list(range(len(q.p)))], 24.)
                    P.append(p); who += [i] * len(p)
                P, who = np.concatenate(P), np.array(who, int)
                ok = ~C.lost(P)
                for lo, hi in changed.get(C.name, ()): ok &= ~((P > np.array(lo) - 3) & (P < np.array(hi) + 3)).all(1)
                for a in range(3):
                    for d in (-3., 3.):
                        k = np.where(ok)[0]; m = np.zeros(3); m[a] = d
                        if len(k): ok[k] = C.air(P[k] + m)
                if not ok.any(): continue
                if C.name not in reach: reach[C.name] = O.Reach(f'{MAPS}/{AT[C.name][0]}.bsp', AT[C.name][1])
                k = np.where(ok)[0]; hit = set(who[k[reach[C.name].near(P[k])]].tolist())
                if not hit: continue
                # and what continues it
                rest = set(who[k].tolist()) - hit; todo = list(hit)
                L = np.array([q.p.min(0) for q in faces]); H = np.array([q.p.max(0) for q in faces])
                while todo and rest:
                    i = todo.pop(); r = np.array(sorted(rest)); t = r[((L[r] <= H[i] + 1) & (H[r] >= L[i] - 1)).all(1)].tolist()
                    rest -= set(t); hit |= set(t); todo += t
                left, area = [], 0
                for i, q in enumerate(faces):
                    if i not in hit: left.append(q); continue
                    keep = []
                    for f in pieces(q, C):
                        c = f.p.mean(0)[None]; free = C.air(c + q.n * .6)[0] and C.air(c - q.n * .6)[0] and not C.lost(c)[0]
                        free &= not any((c[0] > np.array(lo) - 1).all() and (c[0] < np.array(hi) + 1).all() for lo, hi in changed.get(C.name, ()))
                        if free: area += np.linalg.norm(np.cross(f.p, np.roll(f.p, -1, 0)).sum(0)) / 2
                        else: keep.append(f)
                    left += keep if area else [q]
                w = np.concatenate([faces[i].p for i in hit])
                say('opened', kind, 'of', A.name, 'in', C.name, len(hit), 'faces, area', round(area), w.min(0).round().astype(int).tolist(), w.max(0).round().astype(int).tolist())
                faces = left
            if kind == 'sky': A.kept = [q for q in A.kept if q.mat != 'sky'] + faces
            elif hidden: write(hidden, faces)
        A.store()


class Area:
    def __init__(self, name):
        self.name, self.ob, self.sky = name, OB[name + ' walls'], OB.get(name + ' sky'); self.all = read(self.ob) + (read(self.sky) if self.sky else []); self.kept = list(self.all); self.gone = []
        T = [q.p[[0, i, i + 1]] for q in self.all for i in range(1, len(q.p) - 1)]; T = np.array(T); self.a, self.e, self.f = T[:, 0], T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]

    def air(self, P):
        """Is a place inside of this area, in the air? The original map knows it"""
        if not hasattr(self, 'tree'):
            import struct
            d = open(f'{MAPS}/{AT[self.name][0]}.bsp', 'rb').read(); L = [struct.unpack_from('<ii', d, 4 + 8 * k) for k in range(15)]
            pl = np.frombuffer(d, [('n', '<3f4'), ('d', '<f4'), ('t', '<i4')], L[1][1] // 20, L[1][0]); no = np.frombuffer(d, [('p', '<i4'), ('c', '<2i2'), ('x', '<8u2')], L[5][1] // 24, L[5][0])
            le = np.frombuffer(d, [('c', '<i4'), ('x', 'V24')], L[10][1] // 28, L[10][0]); self.tree = pl['n'][no['p']].astype(float), pl['d'][no['p']].astype(float), no['c'].astype(int), le['c'].astype(int)
        n, dist, ch, con = self.tree; at = np.zeros(len(P), int); q = np.asarray(P, float) - AT[self.name][1]
        while (at >= 0).any():
            k = np.where(at >= 0)[0]; a = at[k]; at[k] = ch[a, ((q[k] * n[a]).sum(1) - dist[a] < 0).astype(int)]
        return ~np.isin(con[-at - 1], (-2, -6))

    def lost(self, P):
        P = np.asarray(P); r = np.zeros(len(P), bool)
        for lo, hi, *_ in self.gone: r |= ((P > lo) & (P < hi)).all(1)
        return r

    def give(self, lo, hi, closed=False):
        self.gone.append((np.array(lo, float), np.array(hi, float), closed))

    def store(self):
        write(self.ob, [q for q in self.kept if q.mat != 'sky' or not self.sky])
        if self.sky: write(self.sky, [q for q in self.kept if q.mat == 'sky'])

    def cut(self):
        for lo, hi, _ in self.gone: self.kept = [r for q in self.kept for r in without(q, (lo, hi))]

    def section(self, ax, at, lo, hi):
        """The outlines of this area in a plane"""
        o = [i for i in range(3) if i != ax]; r = []
        for q in self.all:
            s = q.p[:, ax] - at
            if s.min() >= 0 or s.max() <= 0: continue
            t = [q.p[i] + (q.p[(i + 1) % len(s)] - q.p[i]) * (s[i] / (s[i] - s[(i + 1) % len(s)])) for i in range(len(s)) if (s[i] < 0) != (s[(i + 1) % len(s)] < 0)]
            if len(t) == 2:
                a, b = np.array(t)[:, o]; l, h = lo[o], hi[o]; t0, t1, d = 0., 1., b - a       # only the part in the rectangle
                for k in range(2):
                    if abs(d[k]) < 1e-9:
                        if a[k] < l[k] or a[k] > h[k]: t1 = -1
                        continue
                    x, y = sorted(((l[k] - a[k]) / d[k], (h[k] - a[k]) / d[k])); t0, t1 = max(t0, x), min(t1, y)
                if t1 - t0 > 1e-6: r.append((a + d * t0, a + d * t1))
        return r


def close(areas, sizes):
    """Walls where an area is open towards what it gave up"""
    for A in areas:
        for lo, hi, closed in A.gone:
            for ax in range(3):
                for at, out in ((lo[ax], -1), (hi[ax], 1)):
                    if abs(at) >= INF: continue
                    o = [i for i in range(3) if i != ax]; mine = A.section(ax, at + out * .05, lo, hi)
                    l, h = lo[o].copy(), hi[o].copy(); pts = np.array([p for s in mine for p in s]) if mine else np.zeros((0, 2))
                    if not len(pts): continue
                    big = np.concatenate([q.p for q in A.all]); l = np.maximum(l, big.min(0)[o] - 8); h = np.minimum(h, big.max(0)[o] + 8)
                    seg = list(mine)
                    if not closed:
                        for C in areas:
                            if C is not A: seg += C.section(ax, at - out * .05, lo, hi)
                    # borders of every box that touches this plane, so that no triangle lies half in one
                    for C in areas:
                        for a, b, _ in C.gone:
                            for k in range(2):
                                for v in (a[o[k]], b[o[k]]):
                                    if l[k] < v < h[k]: p, q = l.copy(), h.copy(); p[k] = q[k] = v; seg.append((p, q))
                    c = [np.array((l[0], l[1])), np.array((h[0], l[1])), np.array((h[0], h[1])), np.array((l[0], h[1]))]; seg += [(c[i], c[(i + 1) % 4]) for i in range(4)]
                    V, E, ix = [], [], {}
                    for p, q in seg:
                        e = []
                        for r in (p, q):
                            k = tuple(np.round(r * 8).astype(int))
                            if k not in ix: ix[k] = len(V); V.append(Vector((float(r[0]), float(r[1]))))
                            e.append(ix[k])
                        if e[0] != e[1]: E.append(e)
                    V, _, F, *_ = delaunay_2d_cdt(V, E, [], 0, .02)
                    V = np.array([v[:] for v in V]); T = [V[f] for f in F]; T = [t for t in T if abs(np.cross(t[1] - t[0], t[2] - t[0])) > .6]
                    if not T: continue
                    mid = np.zeros((len(T), 3)); mid[:, o] = [t.mean(0) for t in T]; mid[:, ax] = at
                    e = np.zeros(3); e[ax] = out * .3; need = A.air(mid + e) & ~A.lost(mid + e)
                    if not closed:
                        for C in areas:
                            if C is not A: need &= ~(C.air(mid - e) & ~C.lost(mid - e))
                    # a wall that is there already
                    flat = [q for q in A.kept if np.ptp(q.p[:, ax]) < .01 and abs(q.p[0, ax] - at) < .02 and q.n[ax] * out > .9]
                    for q in flat:
                        p = q.p[:, o]; ins = np.ones(len(T), bool); s = np.sign(sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p))))
                        for i in range(len(p)): d = p[(i + 1) % len(p)] - p[i]; w = mid[:, o] - p[i]; ins &= (d[0] * w[:, 1] - d[1] * w[:, 0]) * s > -.05
                        need &= ~ins
                    n = area = 0
                    cen = np.array([q.p.mean(0) for q in A.all])
                    for t, m, y in zip(T, mid, need):
                        if not y: continue
                        p = np.zeros((3, 3)); p[:, o] = t; p[:, ax] = at
                        if np.cross(p[1] - p[0], p[2] - p[0])[ax] * out < 0: p = p[::-1]
                        # looks like the nearest wall
                        cand = np.argsort(np.linalg.norm(np.array([np.clip(m, q.p.min(0), q.p.max(0)) for q in A.all]) - m, axis=1))[:6]; mat = A.all[cand[0]].mat
                        if closed: mat = closed
                        w, hh = sizes.get(mat, (128, 128)); uv = np.stack([p[:, o[0]] / w, p[:, o[1]] / hh], 1); A.kept.append(Poly(p, uv, mat)); n += 1; area += abs(np.cross(t[1] - t[0], t[2] - t[0])) / 2
                    if n: say('closed', A.name, 'xyz'[ax], at, 'triangles', n, 'area', round(area))


def sizes():
    r = {}
    for m in bpy.data.materials:
        for n in (m.node_tree.nodes if m.node_tree else ()):
            if n.type == 'TEX_IMAGE' and n.image: r[m.name] = tuple(n.image.size)
    return r


# --- building ------------------------------------------------------------------------------------------------------------

SIZE = {}                   # size of each texture, filled by start()


def start():
    SIZE.update(sizes())


def flat(p, mat, face_to=None):
    """a face with the texture 1 pixel per unit, looking at a place"""
    p = np.array(p, float); n = np.cross(p[1] - p[0], p[2] - p[0]); n /= np.linalg.norm(n)
    if face_to is not None and n @ (np.array(face_to) - p[0]) < 0: p = p[::-1]; n = -n
    a = int(np.argmax(abs(n))); o = [i for i in range(3) if i != a]; w = SIZE.get(mat, (128, 128))
    return Poly(p, np.stack([p[:, o[0]] / w[0], p[:, o[1]] / w[1]], 1), mat)
def new(name, polys, like, keys={}):
    m = bpy.data.meshes.new(name); m.uv_layers.new(name='UVMap'); o = OB.new(name, m); like.users_collection[0].objects.link(o); o.parent = like.parent; o.matrix_parent_inverse = like.parent.matrix_world.inverted()
    bpy.context.view_layer.update(); write(o, polys)
    for k, v in keys.items(): o[k] = v
    return o
def hull_faces(rings, mat, inward, caps):
    r = []
    N = len(rings[0]); per = np.linalg.norm(np.array(rings[1]) - np.roll(rings[1], -1, 0), axis=1); around = np.r_[0, np.cumsum(per)]; along = 0; w = SIZE.get(mat, (128, 128))
    for a, b in zip(rings, rings[1:]):
        a, b = np.array(a), np.array(b); L = np.linalg.norm(b.mean(0) - a.mean(0)); mid = (a.mean(0) + b.mean(0)) / 2
        for k in range(N):
            j = (k + 1) % N; p = [a[k], b[k], b[j], a[j]]; u = [(along / w[0], around[k] / w[1]), ((along + L) / w[0], around[k] / w[1]), ((along + L) / w[0], around[k + 1] / w[1]), (along / w[0], around[k + 1] / w[1])]
            # four corners are never quite flat: two triangles, folded along the shorter line
            for t in (((0, 1, 2), (0, 2, 3)) if np.linalg.norm(p[0] - p[2]) < np.linalg.norm(p[1] - p[3]) else ((0, 1, 3), (1, 2, 3))):
                q, v = np.array([p[i] for i in t]), np.array([u[i] for i in t]); s = np.cross(q[1] - q[0], q[2] - q[0]) @ (mid - q[0])
                if (s < 0) == inward: q, v = q[::-1], v[::-1]
                r.append(Poly(q, v, mat))
        along += L
    if caps:
        for c, other in ((rings[0], rings[1]), (rings[-1], rings[-2])):
            c = np.array(c); away = c.mean(0) * 2 - np.mean(other, 0)
            for i in range(1, N - 1): r.append(flat([c[0], c[i], c[i + 1]], mat, away))
    return r
def solid(lo, hi, mat, inward=False):
    lo, hi = np.array(lo, float), np.array(hi, float); r = []
    for ax in range(3):
        for at, s in ((lo, -1), (hi, 1)):
            o = [i for i in range(3) if i != ax]; p = np.zeros((4, 3)); p[:, ax] = at[ax]; p[:, o] = [(lo[o[0]], lo[o[1]]), (hi[o[0]], lo[o[1]]), (hi[o[0]], hi[o[1]]), (lo[o[0]], hi[o[1]])]
            c = (lo + hi) / 2; r.append(flat(p, mat, c if inward else c + 2 * (p.mean(0) - c)))
    return r


def within(q, lo, hi):
    return (q.p.min(0) >= np.array(lo) - .6).all() and (q.p.max(0) <= np.array(hi) + .6).all()


def drop(name):
    OB.remove(OB[name]); say('removed', name)


def place(o, at):
    """moves an object to a place"""
    o.matrix_world.translation = Vector(B(np.array(at, float)))


def point(name, at, keys, like):
    """a new entity without a shape, in the same collection as another object"""
    o = OB.new(name, None); o.empty_display_size = .3; like.users_collection[0].objects.link(o); o.parent = like.parent; bpy.context.view_layer.update(); place(o, at)
    for k, x in keys.items(): o[k] = x
    return o


def lamp(name, at, color, power, like, radius=6.0):
    d = like.data.copy(); d.color = color; d.energy = power; o = OB.new(name, d); like.users_collection[0].objects.link(o); o.parent = like.parent; o['_radius'] = radius
    bpy.context.view_layer.update(); place(o, at); return o


def dump(areas):
    """all objects as plain data, for tools/map_overlap.py and other checks"""
    r = []
    for o in OB:
        n = root(o)
        if n not in areas: continue
        keys = {k: v for k, v in o.items() if isinstance(v, (str, int, float))}
        if o.type == 'MESH': r.append(dict(root=n, name=o.name, keys=keys, v=verts(o).round(2).tolist(), f=[list(p.vertices) for p in o.data.polygons], m=[o.data.materials[p.material_index].name if o.data.materials else '' for p in o.data.polygons]))
        else: r.append(dict(root=n, name=o.name, type=o.type, keys=keys, at=G(np.array(o.matrix_world.translation)).round(2).tolist()))
    return r


# --- one thing, one object ----------------------------------------------------------------------------------------------
FIXED = re.compile(r' (walls|sky|ground|banks|water|channel|passage.*|strip)$|^(forest wall|rock channel)')


def separate(most=1000, small=100):
    """Scripts put all drums of a place into one object. In F10 one wants to take hold of one of them: what does not touch the rest becomes
    an object of its own, "swamp drums 3". A cabin (a name that is no plural) stays whole, only the small loose things in it (`small` units at
    most) are taken out. And not when it would be thousands of blades of grass"""
    import bmesh
    done = {}
    for o in [o for o in OB if o.type == 'MESH' and o.parent and o.get('classname') in (None, 'func_illusionary') and not FIXED.search(o.name) and len(o.data.polygons) > 1]:
        many = bool(re.search(r'[^s]s$', o.name))
        if not many and '_made' not in o: continue
        p, polygons = verts(o), [list(f.vertices) for f in o.data.polygons]
        first = list(range(len(p)))

        def find(i):
            while first[i] != i:
                first[i] = first[first[i]]; i = first[i]
            return i
        # the same place is the same corner
        same = {}
        for i, v in enumerate(np.round(p * 4).astype(int).tolist()):
            j = same.setdefault(tuple(v), i)
            if j != i: first[find(i)] = find(j)
        for f in polygons:
            for i in f[1:]: first[find(i)] = find(f[0])
        parts = {}
        for n, f in enumerate(polygons): parts.setdefault(find(f[0]), []).append(n)
        parts = [(ns, p[sorted({i for n in ns for i in polygons[n]})]) for ns in parts.values()]
        parts = [[ns, v.min(0) - .6, v.max(0) + .6] for ns, v in parts]
        # a label on a drum, a branch of a tree: its middle is inside the box of something larger, and belongs to that
        parts.sort(key=lambda q: -float(np.prod(q[2] - q[1])))
        lo, hi, to = np.array([q[1] for q in parts]), np.array([q[2] for q in parts]), list(range(len(parts)))
        for i, q in enumerate(parts):
            c = (q[1] + q[2]) / 2
            inside = np.flatnonzero((lo[:i] <= c).all(1) & (hi[:i] >= c).all(1))
            if len(inside): to[i] = to[int(min(inside, key=lambda k: np.linalg.norm((lo[k] + hi[k]) / 2 - c)))]
        whole = {}
        for i, q in enumerate(parts):
            w = whole.setdefault(to[i], [[], q[1], q[2]])
            w[0] += q[0]; w[1] = np.minimum(w[1], q[1]); w[2] = np.maximum(w[2], q[2])
        parts = list(whole.values())
        if not many:
            rest = [q for q in parts if (q[2] - q[1]).max() > small]
            parts = [q for q in parts if (q[2] - q[1]).max() <= small]
            if not rest or not parts: continue
        elif len(parts) < 2: continue
        if len(parts) > most: continue
        parts.sort(key=lambda q: tuple(np.round((q[1] + q[2]) / 2).tolist()))
        name = o.name
        for k, (ns, _, _) in enumerate(parts):
            c = o.copy(); c.data = o.data.copy(); c.name = f'{name} {k + 1}'
            for col in o.users_collection: col.objects.link(c)
            bm = bmesh.new(); bm.from_mesh(c.data); bm.faces.ensure_lookup_table(); mine = set(ns)
            bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.index not in mine], context='FACES')
            bm.to_mesh(c.data); bm.free()
        if many: OB.remove(o)
        else:
            bm = bmesh.new(); bm.from_mesh(o.data); bm.faces.ensure_lookup_table(); mine = {n for q in parts for n in q[0]}
            bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.index in mine], context='FACES')
            bm.to_mesh(o.data); bm.free()
        done[name] = len(parts)
    say('single things', done)


def furniture():
    """The original maps have tables and beds as a part of their walls. They become objects, too: see things.py. The name has the place in
    the area, so that it stays the same when something else changes"""
    import things
    done = {}
    for o in [o for o in OB if o.type == 'MESH' and o.parent and o.name.endswith(' walls') and 'invisible' not in o.name and not o.get('classname')]:
        area, faces = root(o), read(o)
        walls, found, why = things.Walls([(q.p, q.uv, q.mat) for q in faces]).split()
        if not found: continue
        at = np.array(AT[area][1], float) if area in AT else np.zeros(3)
        write(o, [Poly(*f) for f in walls])
        for fs, mat in found:
            p = np.concatenate([f[0] for f in fs]); c = np.round((p.min(0) + p.max(0)) / 2 - at).astype(int)
            what = re.sub(r'^(nm|rt|lab1|c\d\w*)_|[^a-z]', ' ', mat.lower()).split() or ['thing']
            new(f'{area} {what[0]} {c[0]} {c[1]} {c[2]}', [Poly(*f) for f in fs], o)
        done[area] = len(found)
    say('things taken out of the walls', done)
