"""The bottle of v_molotov.mdl: takes the place of the dynamite in the hand of v_tnt.mdl.

A lathed, ten-sided bottle in the frame of joint37 (the bone of what the right hand holds): +Y is the
top. Its parts are meshes of their own, told apart by their textures:
  mol_glass   drawn as glass by the renderer
  mol_liquid  the inside, full to the brim; the renderer cuts it off at the surface of the liquid
              (engine/ref/gl/gl_liquid.c), so it must stay closed and smaller than the glass
  mol_label, mol_rag
"""

from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw

import goldsrc_mdl as g

BONE = "joint37"
CENTRE = (0.13, -0.1)
SIDES = 10
# height, radius
OUTSIDE = [(-5.7, 0.0), (-5.7, 1.28), (-5.45, 1.42), (0.3, 1.42), (0.95, 1.2), (1.6, 0.72), (2.1, 0.5), (3.45, 0.46), (3.5, 0.6), (3.95, 0.58), (3.95, 0.34)]
INSIDE = [(-5.4, 0.0), (-5.4, 1.18), (-5.2, 1.29), (0.25, 1.29), (0.85, 1.08), (1.5, 0.6), (2.05, 0.37), (3.0, 0.34), (3.0, 0.0)]
LABEL = [(-4.7, 1.45), (-2.0, 1.45)]


def _noise(h, w, cells, seed):
    rng = np.random.default_rng(seed)
    small = (rng.random((max(2, h // cells), max(2, w // cells))) * 255).astype(np.uint8)
    return np.array(Image.fromarray(small).resize((w, h), Image.BILINEAR), np.float32) / 255


def _texture(name, rgb, flags=0):
    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), "RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = img.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    h, w = rgb.shape[:2]
    return g.Texture(name, flags, w, h, bytes(np.array(img, np.uint8).ravel()), bytes(pal))


def _glass():
    n = _noise(64, 64, 8, 1)[..., None]
    img = np.array([96, 128, 62], np.float32) * (0.85 + 0.3 * n)
    img[:, 20:22] *= 1.25  # the seam of the mould
    return _texture("mol_glass.bmp", img)


def _shine():
    img = np.ones((16, 16, 3), np.float32) * np.array([150, 176, 138], np.float32)
    img[:, ::5] *= 0.8
    return _texture("mol_shine.bmp", img)


def _liquid():
    n = _noise(32, 32, 6, 2)[..., None]
    return _texture("mol_liquid.bmp", np.array([150, 96, 30], np.float32) * (0.88 + 0.24 * n))


def _label():
    w, h = 128, 64
    img = Image.new("RGB", (w, h), (168, 150, 112))
    d = ImageDraw.Draw(img)
    d.rectangle((0, 3, w, 5), fill=(92, 30, 24))
    d.rectangle((0, h - 7, w, h - 5), fill=(92, 30, 24))
    for x0 in (0, 64):
        d.rectangle((x0 + 8, 13, x0 + 55, 27), fill=(92, 30, 24))
        for i, x in enumerate(range(x0 + 12, x0 + 52, 6)):  # letters nobody can read any more
            d.rectangle((x, 16, x + 3, 24), fill=(178, 160, 120))
            d.point((x + 1 + i % 2, 19 + i % 3), fill=(92, 30, 24))
        d.polygon([(x0 + 32, 31), (x0 + 38, 41), (x0 + 26, 41)], fill=(64, 52, 40))
        for y in (45, 49, 53):
            d.line((x0 + 12, y, x0 + 50 - (y % 7), y), fill=(110, 96, 72))
    a = np.array(img, np.float32)
    n1, n2 = _noise(h, w, 10, 3)[..., None], _noise(h, w, 2, 4)[..., None]
    a *= 0.62 + 0.3 * n1 + 0.2 * n2
    a = np.where(n1 > 0.78, a * np.array([0.62, 0.5, 0.36]), a)  # stains
    return _texture("mol_label.bmp", a)


def _rag():
    w = h = 64
    n1, n2 = _noise(h, w, 9, 5)[..., None], _noise(h, w, 1, 6)[..., None]
    weave = (0.92 + 0.08 * ((np.add.outer(np.arange(h), np.arange(w)) % 2)))[..., None]
    a = np.array([150, 138, 116], np.float32) * (0.62 + 0.35 * n1 + 0.15 * n2) * weave
    # soaked below, with a red stripe of the tea towel it was
    a[:, 28:32] = a[:, 28:32] * np.array([0.9, 0.42, 0.36])
    a[36:] *= np.array([0.72, 0.6, 0.42])
    return _texture("mol_rag.bmp", a)


class _Mesh:
    def __init__(self, bone, texture):
        self.bone, self.w, self.h, self.tris = bone, texture.width, texture.height, []

    def vertex(self, p, n, uv):
        return g.Vertex(self.bone, tuple(float(x) for x in p), self.bone, tuple(float(x) for x in n),
                        int(round(min(self.w - 1, max(0, uv[0] * (self.w - 1))))), int(round(min(self.h - 1, max(0, uv[1] * (self.h - 1))))))

    def face(self, points, uvs, normals, out):
        """A convex face; `out` is a direction that points out of the body."""
        P = [np.array(p, float) for p in points]
        for i in range(1, len(P) - 1):
            t = [0, i, i + 1]
            c = np.cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]])
            if np.linalg.norm(c) < 1e-6:
                continue
            if np.dot(c, out) < 0:
                t = [0, i + 1, i]
            self.tris.append(tuple(self.vertex(P[k], normals[k], uvs[k]) for k in t))


def _lathe(mesh, profile, v_range=None):
    lo, hi = min(p[0] for p in profile), max(p[0] for p in profile)
    cx, cz = CENTRE

    def ring(y, r, k):
        a = 2 * math.pi * k / SIDES
        return np.array([cx + r * math.cos(a), y, cz + r * math.sin(a)])

    slopes = []
    for (y0, r0), (y1, r1) in zip(profile, profile[1:]):
        n = np.array([y1 - y0, r0 - r1], float)  # radial, up
        slopes.append(n / max(np.linalg.norm(n), 1e-9))

    def normal(i, seg, k):  # smooth where the profile bends softly
        s = slopes[seg].copy()
        other = seg - 1 if i == seg else seg + 1
        if 0 <= other < len(slopes) and np.dot(slopes[other], s) > 0.6:
            s = s + slopes[other]
            s /= np.linalg.norm(s)
        a = 2 * math.pi * k / SIDES
        return np.array([s[0] * math.cos(a), s[1], s[0] * math.sin(a)])

    for i in range(len(profile) - 1):
        (y0, r0), (y1, r1) = profile[i], profile[i + 1]
        for k in range(SIDES):
            a = 2 * math.pi * (k + 0.5) / SIDES
            out = np.array([slopes[i][0] * math.cos(a), slopes[i][1], slopes[i][0] * math.sin(a)])
            v = lambda y: 1 - (y - lo) / (hi - lo)
            u0, u1 = k / SIDES, (k + 1) / SIDES
            corners = [(y0, r0, k, u0, i), (y0, r0, k + 1, u1, i), (y1, r1, k + 1, u1, i + 1), (y1, r1, k, u0, i + 1)]
            mesh.face([ring(y, r, kk) for y, r, kk, _, _ in corners], [(u, v(y)) for y, _, _, u, _ in corners],
                      [normal(j, i, kk) for _, _, kk, _, j in corners], out)


def _shine_mesh(mesh):
    """Painted light on the glass, as in the old game: narrow strips that never leave the bottle."""
    cx, cz = CENTRE
    for turn, wide, low, high in ((3, 0.24, 0, 99), (3.55, 0.10, 0, 99), (8, 0.14, 0, 99)):
        for i in range(2, len(OUTSIDE) - 3):
            (y0, r0), (y1, r1) = OUTSIDE[i], OUTSIDE[i + 1]
            if i == 2:
                y0 = LABEL[1][0] + 0.12     # the label is matt
            q, n = [], []
            for y, r, side in ((y0, r0, -1), (y0, r0, 1), (y1, r1, 1), (y1, r1, -1)):
                a = 2 * math.pi * (math.floor(turn) + 0.5 + (turn % 1) * 0.6) / SIDES
                flat = r * math.cos(math.pi / SIDES) + 0.015
                w = wide * min(1.0, r / 1.0) * side
                q.append(np.array([cx + flat * math.cos(a) - w * math.sin(a), y, cz + flat * math.sin(a) + w * math.cos(a)]))
                n.append(np.array([math.cos(a), 0.0, math.sin(a)]))
            mesh.face(q, [(0, 1), (1, 1), (1, 0), (0, 0)], n, n[0])


def _rag_mesh(mesh):
    """Stuffed into the neck, bunched above it, one end hanging down to where the lighter comes."""
    cx, cz = CENTRE
    rng = np.random.default_rng(7)
    rings = [(3.6, 0.36), (3.95, 0.4), (4.25, 0.62), (4.6, 0.5), (4.95, 0.62), (5.15, 0.24)]
    pts = []
    for y, r in rings:
        row = []
        for k in range(6):
            a = 2 * math.pi * k / 6
            rr = r * rng.uniform(0.75, 1.25)
            row.append(np.array([cx + rr * math.cos(a), y + rng.uniform(-0.1, 0.1), cz + rr * math.sin(a)]))
        pts.append(row)
    for i in range(len(rings) - 1):
        for k in range(6):
            q = [pts[i][k], pts[i][(k + 1) % 6], pts[i + 1][(k + 1) % 6], pts[i + 1][k]]
            c = np.mean(q, axis=0)
            out = np.array([c[0] - cx, 0.0, c[2] - cz])
            n = np.cross(q[2] - q[0], q[3] - q[1])
            n = n / max(np.linalg.norm(n), 1e-9)
            n = n if np.dot(n, out) > 0 else -n
            uv = [(k / 6, 0.5 - i / 12), ((k + 1) / 6, 0.5 - i / 12), ((k + 1) / 6, 0.5 - (i + 1) / 12), (k / 6, 0.5 - (i + 1) / 12)]
            mesh.face(q, uv, [n] * 4, out)
    top = pts[-1]
    mesh.face(top, [(0.5, 0.05)] * 6, [np.array([0, 1.0, 0])] * 6, np.array([0, 1.0, 0]))
    # the hanging end, both sides
    side = np.array([-0.25, 0.0, 1.0]) / math.hypot(0.25, 1)
    path = [((0.45, 4.35, 0.15), 0.4), ((0.95, 4.1, 0.3), 0.5), ((1.12, 3.2, 0.42), 0.46), ((1.3, 2.3, 0.5), 0.54), ((1.52, 1.35, 0.6), 0.4)]
    for (a, wa), (b, wb), i in zip(path, path[1:], range(len(path))):
        a, b = np.array(a) + [cx, 0, cz], np.array(b) + [cx, 0, cz]
        q = [a - side * wa, a + side * wa, b + side * wb, b - side * wb]
        n = np.cross(q[1] - q[0], q[3] - q[0])
        n /= np.linalg.norm(n)
        n = n if n[0] > 0 else -n
        v0, v1 = 0.45 + i * 0.13, 0.45 + (i + 1) * 0.13
        uv = [(0.05, v0), (0.95, v0), (0.95, v1), (0.05, v1)]
        thick = n * 0.05
        mesh.face([p + thick for p in q], uv, [n] * 4, n)
        mesh.face([p - thick for p in q], uv, [-n] * 4, -n)


def molotov_bottle(model):
    bone = model.bone_index(BONE)
    parts = []
    for texture, build in ((_liquid(), lambda m: _lathe(m, INSIDE)), (_rag(), _rag_mesh),
                           (_label(), lambda m: _lathe(m, LABEL)), (_shine(), _shine_mesh), (_glass(), lambda m: _lathe(m, OUTSIDE))):
        model.textures.append(texture)
        for family in model.skinfamilies:
            family.append(len(model.textures) - 1)
        mesh = _Mesh(bone, texture)
        build(mesh)
        parts.append(g.Mesh(len(model.skinfamilies[0]) - 1, mesh.tris))
    old = {"tntside.bmp", "fuse.bmp", "tntb.bmp", "tntt.bmp"}
    done = False
    for part in model.bodyparts:
        for sub in part.models:
            before = len(sub.meshes)
            sub.meshes = [m for m in sub.meshes if model.textures[model.skinfamilies[0][m.skinref]].name.lower() not in old]
            if len(sub.meshes) != before and not done:
                sub.meshes += parts
                done = True
    if not done:
        raise ValueError("no dynamite in this model")
    # who holds the lit bottle sees it: lighting it stops before the arm goes back, throwing begins there
    light = next(q for q in model.sequences if q.name == "pinpull")
    back = [light.frames[0][i] for i in (16, 18, 20)]
    light.frames = [f[:16] for f in light.frames]
    light.numframes = 16
    for q in model.sequences:
        if q.name.startswith("throw"):
            q.frames = [list(back) + list(f) for f in q.frames]
            q.numframes += len(back)
            for ev in q.events:
                ev.frame += len(back)
    return model
