"""Mesh helpers: weld, islands, weight smoothing, plane clipping and caps.

A Mesh is a triangle soup with per-corner position/uv plus per-corner weights; `weld` maps corners
to shared points whenever topology (smoothing, islands, cut loops) is needed.
"""
import numpy as np


class Mesh:
    def __init__(self, pos, uv, tex, weights=None):
        self.pos = np.asarray(pos, float).reshape(-1, 3, 3)   # (T,3,3)
        self.uv = np.asarray(uv, float).reshape(-1, 3, 2)
        self.tex = np.asarray(tex, int)
        self.w = weights                                       # (T,3,J)

    def pick(self, mask):
        return Mesh(self.pos[mask], self.uv[mask], self.tex[mask], None if self.w is None else self.w[mask])

    def __add__(self, o):
        w = None if self.w is None or o.w is None else np.concatenate([self.w, o.w])
        return Mesh(np.concatenate([self.pos, o.pos]), np.concatenate([self.uv, o.uv]),
                    np.concatenate([self.tex, o.tex]), w)

    def __len__(self):
        return len(self.tex)


def weld(pos, eps=1e-2):
    """corner positions (...,3) -> (points, index array shaped like pos[...,0])"""
    p = np.asarray(pos).reshape(-1, 3)
    key = np.round(p / eps).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return p[first], inv.reshape(np.asarray(pos).shape[:-1])


def edges_of(idx):
    e = np.concatenate([idx[:, [0, 1]], idx[:, [1, 2]], idx[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    return e[e[:, 0] != e[:, 1]]


def islands(idx, n):
    """connected component label per welded point"""
    parent = np.arange(n)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b in edges_of(idx):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb
    return np.unique([find(i) for i in range(n)], return_inverse=True)[1]


def smooth_weights(w, idx, iterations, strength=0.5, frozen=None):
    """Laplacian smoothing of per-point weights over the welded mesh."""
    e = edges_of(idx)
    n = len(w)
    deg = np.bincount(e.ravel(), minlength=n).astype(float)[:, None]
    w0 = w.copy()
    for _ in range(iterations):
        s = np.zeros_like(w)
        np.add.at(s, e[:, 0], w[e[:, 1]])
        np.add.at(s, e[:, 1], w[e[:, 0]])
        w = np.where(deg > 0, (1 - strength) * w + strength * s / np.maximum(deg, 1), w)
        if frozen is not None:
            w[frozen] = w0[frozen]
    return w


def limit_weights(w, k=4, floor=0.02):
    """keep the k strongest influences and renormalise"""
    shape = w.shape
    w = w.reshape(-1, shape[-1]).copy()
    if w.shape[1] > k:
        drop = np.argsort(w, 1)[:, :-k]
        np.put_along_axis(w, drop, 0, 1)
    w[w < floor] = 0
    w /= np.maximum(w.sum(1, keepdims=True), 1e-9)
    return w.reshape(shape)


def triangulate(poly2):
    """ear clipping of a simple polygon (N,2) -> triangles as index triples, CCW"""
    idx = list(range(len(poly2)))
    area = sum(poly2[i][0] * poly2[(i + 1) % len(poly2)][1] - poly2[(i + 1) % len(poly2)][0] * poly2[i][1]
               for i in range(len(poly2)))
    if area < 0:
        idx.reverse()
    cross = lambda o, a, b: (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    out = []
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            i, j, l = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = poly2[i], poly2[j], poly2[l]
            if cross(a, b, c) <= 1e-9:
                continue
            if any(m not in (i, j, l) and cross(a, b, poly2[m]) >= 0 and cross(b, c, poly2[m]) >= 0
                   and cross(c, a, poly2[m]) >= 0 for m in idx):
                continue
            out.append((i, j, l))
            idx.pop(k)
            break
        else:  # degenerate: drop the flattest corner
            k = min(range(len(idx)), key=lambda q: abs(cross(poly2[idx[q - 1]], poly2[idx[q]], poly2[idx[(q + 1) % len(idx)]])))
            idx.pop(k)
    if len(idx) == 3:
        out.append(tuple(idx))
    return out


def clip(mesh, point, normal):
    """Split by a plane. Returns (kept on the +normal side, kept on the -normal side, cut segments (S,2,3)).
    Attributes are interpolated at the cut."""
    n = np.asarray(normal, float) / np.linalg.norm(normal)
    d = (mesh.pos - np.asarray(point)) @ n
    d[np.abs(d) < 1e-4] = 1e-4
    pos_side = (d > 0).all(1)
    neg_side = (d < 0).all(1)
    out = {1: [], -1: []}
    segs = []
    J = mesh.w.shape[-1]
    for t in np.where(~pos_side & ~neg_side)[0]:
        attr = np.concatenate([mesh.pos[t], mesh.uv[t], mesh.w[t]], 1)
        for sign in (1, -1):
            poly = []
            for i in range(3):
                a, b = i, (i + 1) % 3
                if d[t, a] * sign > 0:
                    poly.append(attr[a])
                if d[t, a] * d[t, b] < 0:
                    f = d[t, a] / (d[t, a] - d[t, b])
                    poly.append(attr[a] + f * (attr[b] - attr[a]))
                    if sign == 1:
                        segs.append(poly[-1][:3])
            for i in range(1, len(poly) - 1):
                out[sign].append((np.stack([poly[0], poly[i], poly[i + 1]]), mesh.tex[t]))
    res = []
    for sign, whole in ((1, pos_side), (-1, neg_side)):
        m = mesh.pick(whole)
        if out[sign]:
            a = np.stack([x[0] for x in out[sign]])
            m = m + Mesh(a[..., :3], a[..., 3:5], [x[1] for x in out[sign]], a[..., 5:5 + J])
        res.append(m)
    return res[0], res[1], np.array(segs).reshape(-1, 2, 3)


def loops_from_segments(segs, eps=1e-2):
    """chain cut segments into closed loops of 3D points (small leftovers are closed with a straight edge)"""
    if len(segs) == 0:
        return []
    pts, idx = weld(segs, eps)
    adj = {}
    for a, b in idx:
        if a != b:
            adj.setdefault(a, set()).add(b)
            adj.setdefault(b, set()).add(a)
    loops = []
    # start at loose ends first so open chains are walked whole
    order = sorted(adj, key=lambda k: len(adj[k]))
    used = set()
    for s in order:
        if s in used:
            continue
        loop, cur = [s], s
        used.add(s)
        while True:
            nxt = [q for q in adj[cur] if q not in used]
            if not nxt:
                break
            cur = nxt[0]
            used.add(cur)
            loop.append(cur)
        if len(loop) >= 3:
            loops.append(pts[loop])
    return loops


class Surface:
    """Normals and wound depths. Pieces of a model are looked up in the `whole` it was cut from, so both sides
    of a border agree; only points that the whole does not have (a cut) are worked out from the piece."""
    REACH = 9.0           # how far to look for the other side of the body
    DEEPEST = 4.0

    def __init__(self, whole=None):
        self.whole, self.sinks = whole, None

    @staticmethod
    def faces(pos):
        fn = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
        return fn, fn / np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-9)

    def pool(self, mesh):
        """(points, corner index of the piece, triangles around each point, their positions)"""
        if self.whole is None or self.whole is mesh:
            pts, idx = weld(mesh.pos)
            return pts, idx, idx, mesh.pos
        n = len(self.whole)
        pts, idx = weld(np.concatenate([self.whole.pos, mesh.pos]))
        around = idx.copy()
        # own faces count only at points that the whole does not have
        known = np.zeros(len(pts), bool)
        known[idx[:n]] = True
        around[n:][known[idx[n:]]] = -1
        return pts, idx[n:], around, np.concatenate([self.whole.pos, mesh.pos])

    def normals(self, mesh, crease=60.0):
        """per corner, area-weighted, split where faces differ by more than `crease`"""
        pts, idx, around, pos = self.pool(mesh)
        fn, unit = self.faces(pos)
        own = self.faces(mesh.pos)[1]
        faces = [[] for _ in pts]
        for t, tri in enumerate(around):
            for p in tri:
                if p >= 0:
                    faces[p].append(t)
        cosc = np.cos(np.radians(crease))
        out = np.zeros_like(mesh.pos)
        for t in range(len(idx)):
            for c in range(3):
                f = np.array(faces[idx[t, c]])
                k = f[unit[f] @ own[t] > cosc]
                v = fn[k].sum(0) if len(k) else own[t]
                l = np.linalg.norm(v)
                out[t, c] = v / l if l > 1e-9 else own[t]
        return out

    def sink(self, mesh):
        """Per corner: the direction out of the body times how far a wound may sink there. One value for each
        point, so a wound never tears the surface, and less than half of the local thickness, so the two
        sides of a sheet of cloth never pass each other."""
        pts, idx, around, pos = self.pool(mesh)
        fn, unit = self.faces(pos)
        n = np.zeros_like(pts)
        for c in range(3):
            k = around[:, c] >= 0
            np.add.at(n, around[k, c], fn[k])
        size = np.linalg.norm(n, axis=1)
        n /= np.maximum(size, 1e-9)[:, None]
        centre = pos.mean(1)
        radius = np.linalg.norm(pos - centre[:, None], axis=2).max(1)
        depth = np.zeros(len(pts))
        for p in np.unique(idx):
            if size[p] < 1e-9:
                continue
            near = np.linalg.norm(centre - pts[p], axis=1) < radius + self.REACH
            near &= unit @ n[p] < -.2
            q = closest_on_triangles(pts[p], pos[near]) - pts[p]
            d = np.linalg.norm(q, axis=1)
            d = d[(d > 1e-3) & (q @ n[p] < -.4 * d)]
            depth[p] = min(.42 * d.min(), self.DEEPEST) if len(d) else self.DEEPEST
        return (n * depth[:, None])[idx]


def closest_on_triangles(p, tri):
    """closest point to p on each of (T,3,3)"""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]

    def seg(u, v):
        d = v - u
        t = np.clip(((p - u) * d).sum(1) / np.maximum((d * d).sum(1), 1e-12), 0, 1)
        return u + d * t[:, None]
    n = np.cross(b - a, c - a)
    nn = np.maximum((n * n).sum(1), 1e-12)
    flat = p - n * (((p - a) * n).sum(1) / nn)[:, None]
    side = lambda u, v: (np.cross(v - u, flat - u) * n).sum(1) >= 0
    inside = side(a, b) & side(b, c) & side(c, a)
    best = np.stack([seg(a, b), seg(b, c), seg(c, a)])
    k = np.linalg.norm(best - p, axis=2).argmin(0)
    return np.where(inside[:, None], flat, best[k, np.arange(len(tri))])


def subdivide(pos, uv, tex, alpha=0.6, crease=80.0, longest=0.0):
    """One 1-to-4 split with Phong tessellation: rounds the silhouette of a low-poly body.
    Edge points use the welded normals of both ends, so neighbouring faces always agree (no cracks);
    edges between faces that differ by more than `crease` degrees stay straight. Edges shorter than
    `longest` are not split; a face with one or two long edges is cut to match its neighbours."""
    pts, idx = weld(pos)
    fn = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
    unit = fn / np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-9)
    n = np.zeros_like(pts)
    for c in range(3):
        np.add.at(n, idx[:, c], fn)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    faces = {}
    for t, tri in enumerate(idx):
        for c in range(3):
            faces.setdefault(tuple(sorted((tri[c], tri[(c + 1) % 3]))), []).append(t)
    cosc = np.cos(np.radians(crease))

    def mid(a, b):
        m = (pts[a] + pts[b]) / 2
        f = faces[tuple(sorted((a, b)))]
        if len(f) != 2 or unit[f[0]] @ unit[f[1]] < cosc:
            return m
        q = lambda i: m - ((m - pts[i]) @ n[i]) * n[i]
        return (1 - alpha) * m + alpha * (q(a) + q(b)) / 2
    P, U, X = [], [], []
    for t, tri in enumerate(idx):
        c = [pts[i] for i in tri]
        u = uv[t]
        # corners in order with the split edge points between them
        cut = [np.linalg.norm(c[k] - c[(k + 1) % 3]) > longest for k in range(3)]
        e = [mid(tri[k], tri[(k + 1) % 3]) if cut[k] else None for k in range(3)]
        ue = [(u[k] + u[(k + 1) % 3]) / 2 for k in range(3)]
        n_cut = sum(cut)
        if n_cut == 0:
            out = [(c, u)]
        elif n_cut == 3:
            out = [((c[0], e[0], e[2]), (u[0], ue[0], ue[2])), ((e[0], c[1], e[1]), (ue[0], u[1], ue[1])),
                   ((e[2], e[1], c[2]), (ue[2], ue[1], u[2])), ((e[0], e[1], e[2]), (ue[0], ue[1], ue[2]))]
        else:
            # turn the face so that its first edge is split and, with two, the second as well
            r = next(k for k in range(3) if cut[k] and (n_cut == 1 or cut[(k + 1) % 3]))
            a, b, d = r, (r + 1) % 3, (r + 2) % 3
            if n_cut == 1:
                out = [((c[a], e[a], c[d]), (u[a], ue[a], u[d])), ((e[a], c[b], c[d]), (ue[a], u[b], u[d]))]
            else:
                out = [((e[a], c[b], e[b]), (ue[a], u[b], ue[b])), ((c[a], e[a], e[b]), (u[a], ue[a], ue[b])),
                       ((c[a], e[b], c[d]), (u[a], ue[b], u[d]))]
        for tp, tu in out:
            P.append(tp); U.append(tu); X.append(tex[t])
    return np.array(P), np.array(U), np.array(X)
