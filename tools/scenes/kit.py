"""Building models and maps from code: shapes, pixel textures and an exporter.

Everything is in game units, X forward, Y left, Z up. A shape is a grid of points or a list of triangles; `Model`
collects them by bodygroup, material and joint and turns itself into the Asset that tools/mobs/glb.py writes.
"""
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'mobs'))
import glb                      # noqa: E402
import meshops as mo            # noqa: E402
import rig as rg                # noqa: E402

V = lambda *a: np.array(a, float)       # noqa: E731


def unit(v):
    v = np.asarray(v, float)
    return v / max(np.linalg.norm(v), 1e-9)


# --- shapes: grids of points (rows, columns, 3) ----------------------------------------------------

def grid(rows):
    return np.array(rows, float)


def tube(path, radius, sides=8, turn=0.0, flat=1.0, up=None):
    """A pipe along points. radius: a number or one for each point; flat squeezes it."""
    path = np.asarray(path, float)
    r = np.broadcast_to(np.asarray(radius, float), (len(path),))
    rows, side = [], None
    for i, p in enumerate(path):
        d = unit(path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)])
        if side is None:
            ref = np.asarray(up, float) if up is not None else (V(0, 0, 1) if abs(d[2]) < .9 else V(1, 0, 0))
            side = unit(np.cross(ref, d))
        side = unit(side - d * np.dot(side, d))
        top = np.cross(d, side)
        a = np.linspace(0, 2 * math.pi, sides + 1) + turn
        rows.append(p + r[i] * (np.cos(a)[:, None] * side + flat * np.sin(a)[:, None] * top))
    return np.array(rows)


def ring(centre, axis, radius, thick, around=24, sides=6, start=0.0, end=2 * math.pi, first=None):
    """A torus, or a part of one."""
    axis = unit(axis)
    u = unit(first if first is not None else np.cross(axis, V(0, 0, 1) if abs(axis[2]) < .9 else V(1, 0, 0)))
    u = unit(u - axis * np.dot(u, axis))
    w = np.cross(axis, u)
    rows = []
    for t in np.linspace(start, end, around + 1):
        out = math.cos(t) * u + math.sin(t) * w
        rows.append([centre + out * (radius + thick * math.cos(a)) + axis * thick * math.sin(a) for a in np.linspace(0, 2 * math.pi, sides + 1)])
    return np.array(rows)


def turned(profile, origin, axis, sides=12, first=None):
    """A lathe: profile = [(distance along the axis, radius)]"""
    axis = unit(axis)
    u = unit(first if first is not None else np.cross(axis, V(0, 0, 1) if abs(axis[2]) < .9 else V(1, 0, 0)))
    w = np.cross(axis, u)
    a = np.linspace(0, 2 * math.pi, sides + 1)
    return np.array([origin + axis * d + r * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * w) for d, r in profile])


def disc(centre, axis, radius, sides=16, first=None, wide=1.0):
    axis = unit(axis)
    u = unit(first if first is not None else np.cross(axis, V(0, 0, 1) if abs(axis[2]) < .9 else V(1, 0, 0)))
    w = np.cross(axis, u)
    a = np.linspace(0, 2 * math.pi, sides + 1)
    rim = np.asarray(centre, float) + radius * (np.cos(a)[:, None] * u * wide + np.sin(a)[:, None] * w)
    return np.array([np.broadcast_to(np.asarray(centre, float), rim.shape), rim])


def box(lo, hi):
    """six grids, each looking out"""
    (a, b, c), (d, e, f) = lo, hi
    P = lambda *v: np.array(v, float)           # noqa: E731
    return [P([(a, b, f), (a, e, f)], [(d, b, f), (d, e, f)]), P([(a, b, c), (d, b, c)], [(a, e, c), (d, e, c)]),
            P([(d, b, c), (d, b, f)], [(d, e, c), (d, e, f)]), P([(a, b, c), (a, e, c)], [(a, b, f), (a, e, f)]),
            P([(a, e, c), (d, e, c)], [(a, e, f), (d, e, f)]), P([(a, b, c), (a, b, f)], [(d, b, c), (d, b, f)])]


def mirror(points):
    return np.asarray(points, float) * V(1, -1, 1)


# --- a model ---------------------------------------------------------------------------------------

class Model:
    def __init__(self):
        self.parts = {}                 # (group, choice) -> [(tri, uv, material, joint)]
        self.materials, self.pictures, self.look = [], [], {}
        self.group, self.joint = 'body', 'root'

    def material(self, name, picture, **look):
        """look: what textures.json says about it: roughnessDefault, metallicDefault, emissiveMult ..."""
        self.materials.append(name)
        self.pictures.append(np.asarray(picture))
        self.look[name] = look

    def tris(self, pos, uv, material, joint=None, group=None):
        g = group or self.group
        g = g if isinstance(g, tuple) else (g, 0)
        self.parts.setdefault(g, []).append((np.asarray(pos, float).reshape(-1, 3, 3), np.asarray(uv, float).reshape(-1, 3, 2),
                                             self.materials.index(material), joint or self.joint))

    def add(self, points, material, uv=None, scale=16.0, away=None, toward=None, both=False, joint=None, group=None, repeat=None):
        """points: a grid, or a list of them. Its front looks away from a point or along `toward`.
        uv: (u0, v0, u1, v1) over the whole grid, or None: `scale` units for one picture, `repeat`: (u, v) times"""
        if isinstance(points, list):
            for p in points:
                self.add(p, material, uv, scale, away, toward, both, joint, group, repeat)
            return self
        P = np.asarray(points, float)
        n, m = P.shape[:2]
        if uv is not None or repeat is not None:
            u0, v0, u1, v1 = uv if uv is not None else (0, 0, *repeat)
            T = np.stack(np.meshgrid(np.linspace(u0, u1, m), np.linspace(v0, v1, n)), -1)
        else:
            along = np.concatenate([[0], np.linalg.norm(np.diff(P, axis=1), axis=2).mean(0).cumsum()])
            down = np.concatenate([[0], np.linalg.norm(np.diff(P, axis=0), axis=2).mean(1).cumsum()])
            su, sv = scale if isinstance(scale, tuple) else (scale, scale)
            T = np.stack(np.meshgrid(along / su, down / sv), -1)
        a, b, c, d = P[:-1, :-1], P[1:, :-1], P[1:, 1:], P[:-1, 1:]
        ta, tb, tc, td = T[:-1, :-1], T[1:, :-1], T[1:, 1:], T[:-1, 1:]
        pos = np.concatenate([np.stack([a, b, c], 2).reshape(-1, 3, 3), np.stack([a, c, d], 2).reshape(-1, 3, 3)])
        tex = np.concatenate([np.stack([ta, tb, tc], 2).reshape(-1, 3, 2), np.stack([ta, tc, td], 2).reshape(-1, 3, 2)])
        fn = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
        keep = np.linalg.norm(fn, axis=1) > 1e-7
        pos, tex, fn = pos[keep], tex[keep], fn[keep]
        if away is not None:
            wrong = (fn * (pos.mean(1) - np.asarray(away, float))).sum() < 0
        elif toward is not None:
            wrong = (fn @ np.asarray(toward, float)).sum() < 0
        else:                   # closed: the volume must be positive
            wrong = (np.cross(pos[:, 0], pos[:, 1]) * pos[:, 2]).sum() - (fn @ pos.reshape(-1, 3).mean(0)).sum() < 0
        if wrong:
            pos, tex = pos[:, ::-1], tex[:, ::-1]
        self.tris(pos, tex, material, joint, group)
        if both:
            self.tris(pos[:, ::-1], tex[:, ::-1], material, joint, group)
        return self

    def block(self, lo, hi, material, scale=16.0, uv=None, joint=None, group=None):
        lo, hi = np.minimum(lo, hi), np.maximum(lo, hi)
        for g in box(lo, hi):
            self.add(g, material, uv, scale, away=(np.asarray(lo, float) + hi) / 2, joint=joint, group=group)
        return self

    def meshes(self, rig):
        out = {}
        for key, parts in self.parts.items():
            pos = np.concatenate([p[0] for p in parts])
            uv = np.concatenate([p[1] for p in parts])
            tex = np.concatenate([np.full(len(p[0]), p[2]) for p in parts])
            w = np.zeros((len(pos), 3, len(rig.names)))
            i = 0
            for p in parts:
                w[i:i + len(p[0]), :, rig.index(p[3])] = 1
                i += len(p[0])
            out[key] = mo.Mesh(pos, uv, tex, w)
        return out

    def export(self, path, name, rig, clips, info=None, empty=()):
        """empty: bodygroups whose choice 0 shows nothing"""
        meshes, groups = self.meshes(rig), {}
        for (g, choice), m in sorted(meshes.items()):
            groups.setdefault(g, {})[choice] = m
        groups = {g: [(str(i), c.get(i)) for i in range(max(c) + 1)] for g, c in groups.items()}
        mo.Surface.sink = lambda self, mesh: np.zeros_like(mesh.pos)      # nobody shoots at it
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        glb.export(str(path), name, rig, groups, list(zip(self.materials, self.pictures)), clips, info or {})
        return sum(len(m) for m in meshes.values())

    def rules(self, model):
        """entries for rt/data/textures.json"""
        return [{'textureName': f'#{model}/{n}.png', **look} for n, look in self.look.items() if look]


# --- pictures: small and painted, like on the first PlayStation ------------------------------------

def rng(seed):
    return np.random.default_rng(seed)


def noise(size, cells, seed, rough=.5, layers=4):
    """smooth noise that repeats, 0..1"""
    r, out, total, k = rng(seed), np.zeros((size, size)), 0, 1.0
    for _ in range(layers):
        n = max(int(cells), 1)
        a = r.random((n, n))
        t = np.arange(size) * n / size
        i, f = t.astype(int), t % 1
        f = f * f * (3 - 2 * f)
        x0, x1 = i % n, (i + 1) % n
        row = a[:, x0] * (1 - f) + a[:, x1] * f
        out += k * (row[x0] * (1 - f)[:, None] + row[x1] * f[:, None])
        total += k
        k *= rough
        cells *= 2
        if cells > size:
            break
    return out / total


def tint(value, *stops):
    """0..1 to colors: tint(n, (r, g, b), (r, g, b), ...)"""
    c = np.array(stops, float)
    t = np.clip(value, 0, 1) * (len(c) - 1)
    i = np.minimum(t.astype(int), len(c) - 2)
    f = (t - i)[..., None]
    return c[i] * (1 - f) + c[i + 1] * f


def pixels(image, colors=24):
    """to bytes, with few colors and a little dither"""
    a = np.asarray(image, float)
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - .47
    h, w = a.shape[:2]
    step = 255 / colors
    d = np.tile(bayer, (h // 4 + 1, w // 4 + 1))[:h, :w, None] * step
    rgb = np.clip(np.round((a[..., :3] + d) / step) * step, 0, 255)
    return np.concatenate([rgb, a[..., 3:]], 2).astype(np.uint8)


def draw(size, color, seed=None, grain=0):
    """(image, pen) to draw on"""
    w, h = size if isinstance(size, tuple) else (size, size)
    im = Image.new('RGB', (w, h), color)
    if grain:
        n = rng(seed or 0).normal(0, grain, (h, w, 1))
        im = Image.fromarray(np.clip(np.asarray(im, float) + n, 0, 255).astype(np.uint8))
    return im, ImageDraw.Draw(im)


def font(size, name='arialbd.ttf'):
    try:
        return ImageFont.truetype(name, size)
    except OSError:
        return ImageFont.load_default()
