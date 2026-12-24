"""Geometry edits for roster weapons (see steps.py). Each takes a model, returns it."""

from __future__ import annotations

import math

import numpy as np
from PIL import Image

import goldsrc_mdl as g


def _texture(name: str, rgb: np.ndarray, flags: int = 0) -> g.Texture:
    """RGB array -> 8-bit paletted studio texture."""
    img = Image.fromarray(rgb.astype(np.uint8), "RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = img.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    h, w = rgb.shape[:2]
    return g.Texture(name, flags, w, h, bytes(np.array(img, dtype=np.uint8).ravel()), bytes(pal))


def _mesh_verts(model, tex_name):
    out = []
    for bp in model.bodyparts:
        for sm in bp.models:
            for me in sm.meshes:
                if model.textures[model.skinfamilies[0][me.skinref]].name.lower() == tex_name.lower():
                    out.append((sm, me))
    return out


def thin_handle(model, texture="g.bmp", bone="CSO_hammer", below=2.0, factor=0.8, axis=None):
    """Scale the handle (vertices below z=`below` in the bone's frame) towards its axis."""
    bi = model.bone_index(bone)
    pts = np.array([v.pos for _, me in _mesh_verts(model, texture) for t in me.triangles for v in t if v.bone == bi])
    low = pts[pts[:, 2] < below]
    cx, cy = axis if axis else ((low[:, 0].min() + low[:, 0].max()) / 2, (low[:, 1].min() + low[:, 1].max()) / 2)
    for _, me in _mesh_verts(model, texture):
        me.triangles = [tuple(
            g.Vertex(v.bone, (cx + (v.pos[0] - cx) * factor, cy + (v.pos[1] - cy) * factor, v.pos[2]) if v.bone == bi and v.pos[2] < below else v.pos,
                     v.normal_bone, v.normal, v.s, v.t) for v in t) for t in me.triangles]
    return model


# --- fire axe ---------------------------------------------------------------------

def _noise(h, w, scale, seed):
    rng = np.random.default_rng(seed)
    small = rng.random((max(2, h // scale), max(2, w // scale)))
    img = Image.fromarray((small * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)
    return np.array(img, dtype=np.float32) / 255.0


def _fireaxe_texture():
    """256x128: rows 0-63 head (steel edge band at the left, red paint), rows 64-127 wood."""
    W, H = 256, 128
    img = np.zeros((H, W, 3), np.float32)
    # head paint: worn fire-engine red with chips showing dark iron
    n1 = _noise(64, W, 6, 1)
    n2 = _noise(64, W, 2, 2)
    red = np.array([150, 22, 18]) * (0.78 + 0.32 * n1[..., None]) + 18 * (n2[..., None] - 0.5)
    chips = (_noise(64, W, 3, 3) > 0.78)[..., None]
    iron = np.array([52, 48, 46]) * (0.8 + 0.4 * n2[..., None])
    head = np.where(chips, iron, red)
    # grime towards the eye
    head *= (0.85 + 0.15 * np.linspace(1, 0.6, W))[None, :, None]
    # steel cutting edge: ground bright, scratched along the edge
    edge_w = 30
    steel = np.array([150, 152, 156]) * (0.72 + 0.35 * _noise(64, edge_w, 1, 4)[..., None])
    scratches = _noise(64, edge_w, 1, 5)
    steel *= (0.85 + 0.3 * (scratches[..., None] > 0.6))
    grad = np.linspace(1.15, 0.85, edge_w)[None, :, None]
    head[:, :edge_w] = steel * grad
    # rust/blood flecks
    fleck = (_noise(64, W, 1, 6) > 0.9)[..., None]
    head = np.where(fleck, head * 0.55 + np.array([60, 10, 6]) * 0.45, head)
    img[:64] = head
    # wood: varnished ash, grain along u (the handle length), darker where gripped
    yy, xx = np.mgrid[0:64, 0:W].astype(np.float32)
    grain = np.sin((yy * 0.55 + 6 * _noise(64, W, 8, 7)) * 2.2) * 0.5 + 0.5
    fine = _noise(64, W, 1, 8)
    wood = np.array([128, 84, 46]) * (0.72 + 0.22 * grain[..., None] + 0.16 * fine[..., None])
    grip = np.exp(-((xx - 40) / 26) ** 2) + np.exp(-((xx - 150) / 30) ** 2)
    wood *= (1 - 0.28 * grip[..., None])
    img[64:] = wood
    return _texture("fireaxe.bmp", np.clip(img, 0, 255))


def _stations():
    """Head cross-sections along x (blade at -x, pick at +x): (x(u), z(u), half thickness)."""
    k = 7
    us = np.linspace(0, 1, k)

    k_size = 0.85  # head size relative to the hammer it replaces

    def st(xf, zf, t):
        return [(xf(u) * k_size, 9.6 + (zf(u) - 9.6) * k_size) for u in us], t

    return [
        st(lambda u: -9.6 - 1.1 * math.sin(math.pi * u), lambda u: 1.8 + 12.6 * u, 0.08),   # edge, curved
        st(lambda u: -8.0 - 0.8 * math.sin(math.pi * u), lambda u: 2.6 + 11.2 * u, 0.30),   # bevel line
        st(lambda u: -5.2 - 0.2 * math.sin(math.pi * u), lambda u: 5.0 + 7.6 * u, 0.55),    # cheek
        st(lambda u: -1.7, lambda u: 5.8 + 7.0 * u, 1.20),                                  # eye
        st(lambda u: 1.7, lambda u: 5.8 + 7.0 * u, 1.20),
        st(lambda u: 4.2, lambda u: 7.6 + 4.2 * u, 0.85),
        st(lambda u: 8.8, lambda u: 10.0 + 0.5 * u, 0.12),                                  # pick point
    ]


def fireaxe_head(model, texture="g.bmp", bone="CSO_hammer", handle_center=(0.15, -1.1),
                 handle_radius=(0.62, 0.52), handle_z=(-27.0, 12.6)):
    """Replace the CSO hammer with a low-poly pick-head fire axe (same bone, same grip)."""
    bi = model.bone_index(bone)
    tex = _fireaxe_texture()
    model.textures.append(tex)
    ti = len(model.textures) - 1
    for fam in model.skinfamilies:
        fam.append(ti)
    skinref = len(model.skinfamilies[0]) - 1
    W, H = tex.width, tex.height
    cx, cy = handle_center
    tris = []

    def V(p, n, s, t):
        return g.Vertex(bi, tuple(float(x) for x in p), bi, tuple(float(x) for x in n),
                        int(round(min(W - 1, max(0, s)))), int(round(min(H - 1, max(0, t)))))

    def quad(a, b, c, d, uv, inside):
        """Flat-shaded quad facing away from `inside` (cross(b-a, c-a) . normal > 0)."""
        P = [np.array(p, float) for p in (a, b, c, d)]
        n = np.cross(P[2] - P[0], P[3] - P[1])
        if np.linalg.norm(n) < 1e-9:
            return
        n /= np.linalg.norm(n)
        if np.dot(n, np.mean(P, axis=0) - np.array(inside, float)) < 0:
            P, uv, n = [P[0], P[3], P[2], P[1]], [uv[0], uv[3], uv[2], uv[1]], -n
        vs = [V(p, n, *q) for p, q in zip(P, uv)]
        for tri in ((vs[0], vs[1], vs[2]), (vs[0], vs[2], vs[3])):
            pa, pb, pc = (np.array(v.pos) for v in tri)
            if np.linalg.norm(np.cross(pb - pa, pc - pa)) > 1e-9:
                tris.append(tri)

    def head_uv(x, z):
        return ((x + 10.8) / 20.0 * (W - 1), (14.6 - z) / 13.2 * 63)

    # head: stations of points (x, z) at +y and -y
    S = _stations()
    mid_z = 9.0
    for i in range(len(S) - 1):
        (pa, ta), (pb, tb) = S[i], S[i + 1]
        for j in range(len(pa) - 1):
            for side in (1, -1):
                a = (pa[j][0], cy + side * ta, pa[j][1])
                b = (pb[j][0], cy + side * tb, pb[j][1])
                c = (pb[j + 1][0], cy + side * tb, pb[j + 1][1])
                d = (pa[j + 1][0], cy + side * ta, pa[j + 1][1])
                ctr = np.mean([a, b, c, d], axis=0)
                quad(a, b, c, d, [head_uv(p[0], p[2]) for p in (a, b, c, d)], (ctr[0], cy, ctr[2]))
        # top and bottom faces
        for j in (0, len(pa) - 1):
            a = (pa[j][0], cy + ta, pa[j][1])
            b = (pb[j][0], cy + tb, pb[j][1])
            c = (pb[j][0], cy - tb, pb[j][1])
            d = (pa[j][0], cy - ta, pa[j][1])
            ctr = np.mean([a, b, c, d], axis=0)
            quad(a, b, c, d, [head_uv(p[0], p[2]) for p in (a, b, c, d)], (ctr[0], cy, mid_z if j == 0 else ctr[2] - 3))
    # end caps (blade edge, pick point)
    for i in (0, len(S) - 1):
        pts, t = S[i]
        for j in range(len(pts) - 1):
            a = (pts[j][0], cy + t, pts[j][1])
            b = (pts[j + 1][0], cy + t, pts[j + 1][1])
            c = (pts[j + 1][0], cy - t, pts[j + 1][1])
            d = (pts[j][0], cy - t, pts[j][1])
            quad(a, b, c, d, [head_uv(p[0], p[2]) for p in (a, b, c, d)], (0.0, cy, a[2]))

    # handle: octagonal, slight swell at the butt
    z0, z1 = handle_z
    rings = [z0, z0 + 0.6, z0 + 2.2, z0 + 4.0, -12.0, 0.0, 6.0, z1]
    swell = [0.85, 1.12, 1.08, 1.0, 1.0, 0.96, 0.92, 0.92]
    n_side = 8

    def ring_pt(z, k, sc):
        a = 2 * math.pi * k / n_side
        return (cx + handle_radius[0] * sc * math.cos(a), cy + handle_radius[1] * sc * math.sin(a), z)

    for r in range(len(rings) - 1):
        za, zb = rings[r], rings[r + 1]
        for k in range(n_side):
            a = ring_pt(za, k, swell[r])
            b = ring_pt(za, k + 1, swell[r])
            c = ring_pt(zb, k + 1, swell[r + 1])
            d = ring_pt(zb, k, swell[r + 1])
            u = lambda z: (z - z0) / (z1 - z0) * (W - 1)
            v = lambda kk: 64 + kk / n_side * 63
            quad(a, b, c, d, [(u(za), v(k)), (u(za), v(k + 1)), (u(zb), v(k + 1)), (u(zb), v(k))], (cx, cy, (za + zb) / 2))
    # butt cap
    centre = (cx, cy, z0)
    for k in range(n_side):
        a = ring_pt(z0, k, swell[0])
        b = ring_pt(z0, k + 1, swell[0])
        n = (0.0, 0.0, -1.0)
        tris.append((V(centre, n, 4, 96), V(b, n, 2, 64 + (k + 1) * 8), V(a, n, 2, 64 + k * 8)))

    # replace the hammer mesh
    for sm, me in _mesh_verts(model, texture):
        sm.meshes.remove(me)
        sm.meshes.append(g.Mesh(skinref, tris))
        tris = []  # only once
    return model


from molotov import molotov_bottle  # noqa: E402,F401 - the bottle in place of the dynamite
