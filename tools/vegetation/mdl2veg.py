"""Convert GoldSrc tree models (MDL v10) into RTGL1 vegetation meshes.

For every model writes two variants into <out>/models:
  <name>.alpha.vegm  original triangles; masked textures stay alpha-tested
  <name>.cut.vegm    (and .cutlo.vegm, 3x coarser) masked triangles replaced by opaque cut-out geometry traced from the alpha mask,
                     so ray tracing never runs the alpha test for them
and every texture as <out>/textures/<model>_<texture>.png (transparent texels filled with nearby colour).

.vegm layout (little endian):
  char[4] 'VEGM', u32 version=1, u32 partCount, f32 bbox[6] (min xyz, max xyz)
  per part: char[64] texture name, u32 flags (1 = alpha tested, 2 = foliage), u32 vertexCount, u32 indexCount,
            vertexCount * (f32 pos[3], f32 normal[3], f32 uv[2]), indexCount * u32

Usage: python mdl2veg.py <out dir> <model.mdl>... [--band 2.5]
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mdl10  # noqa: E402

FLAG_ALPHA = 1
FLAG_FOLIAGE = 2


def dilate_rgba(rgba, steps=8):
    """Fill transparent texels with the average of opaque neighbours, repeatedly."""
    rgb = rgba[..., :3].astype(np.float32)
    known = rgba[..., 3] > 127
    for _ in range(steps):
        if known.all():
            break
        acc = np.zeros_like(rgb)
        cnt = np.zeros(known.shape, np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dx == 0 and dy == 0:
                    continue
                k = np.roll(np.roll(known, dy, 0), dx, 1)
                acc += np.roll(np.roll(rgb, dy, 0), dx, 1) * k[..., None]
                cnt += k
        grow = (~known) & (cnt > 0)
        rgb[grow] = acc[grow] / cnt[grow][:, None]
        known = known | grow
    if not known.all():
        rgb[~known] = rgb[known].mean(0) if known.any() else 0
    out = rgba.copy()
    out[..., :3] = np.clip(rgb + 0.5, 0, 255).astype(np.uint8)
    return out


def clip_poly(poly, a, b, c):
    """Sutherland-Hodgman clip of a convex/any polygon (list of 2D) against triangle abc (any winding)."""
    tri = [a, b, c]
    area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    if area < 0:
        tri = [a, c, b]
    for i in range(3):
        p0, p1 = tri[i], tri[(i + 1) % 3]
        ex, ey = p1[0] - p0[0], p1[1] - p0[1]

        def side(q):
            return ex * (q[1] - p0[1]) - ey * (q[0] - p0[0])

        res = []
        n = len(poly)
        for j in range(n):
            cur, nxt = poly[j], poly[(j + 1) % n]
            sc, sn = side(cur), side(nxt)
            if sc >= 0:
                res.append(cur)
            if (sc >= 0) != (sn >= 0):
                t = sc / (sc - sn)
                res.append((cur[0] + (nxt[0] - cur[0]) * t, cur[1] + (nxt[1] - cur[1]) * t))
        poly = res
        if len(poly) < 3:
            return []
    return poly


def bary(p, a, b, c):
    v0 = (b[0] - a[0], b[1] - a[1])
    v1 = (c[0] - a[0], c[1] - a[1])
    v2 = (p[0] - a[0], p[1] - a[1])
    den = v0[0] * v1[1] - v1[0] * v0[1]
    if abs(den) < 1e-12:
        return 1.0, 0.0, 0.0
    w1 = (v2[0] * v1[1] - v1[0] * v2[1]) / den
    w2 = (v0[0] * v2[1] - v2[0] * v0[1]) / den
    return 1 - w1 - w2, w1, w2


class Part:
    def __init__(self, texname, flags):
        self.texname = texname
        self.flags = flags
        self.v = []  # (px,py,pz,nx,ny,nz,u,v)
        self.i = []

    def add_tri(self, verts):
        base = len(self.v)
        self.v.extend(verts)
        self.i.extend((base, base + 1, base + 2))

    def add_fan(self, verts):
        base = len(self.v)
        self.v.extend(verts)
        for k in range(1, len(verts) - 1):
            self.i.extend((base, base + k, base + k + 1))


def cut_triangle(part, alpha, P, N, T, band_world, tw, th):
    """Emit opaque geometry covering the alpha>=0.5 area of one textured triangle."""
    a, b, c = (tuple(T[0]), tuple(T[1]), tuple(T[2]))
    uv_area = abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) * 0.5
    w_area = np.linalg.norm(np.cross(P[1] - P[0], P[2] - P[0])) * 0.5
    if uv_area < 1e-6 or w_area < 1e-6:
        return 0
    world_per_texel = np.sqrt(w_area / uv_area)
    band = max(1, int(round(band_world / max(world_per_texel, 1e-6))))
    vmin, vmax = int(np.floor(T[:, 1].min())), int(np.ceil(T[:, 1].max()))
    umin, umax = int(np.floor(T[:, 0].min())), int(np.ceil(T[:, 0].max()))
    emitted = 0
    for v0 in range(vmin, vmax, band):
        v1 = min(v0 + band, vmax)
        rows = np.arange(v0, v1) % th
        ncell = (umax - umin + band - 1) // band
        cols = (umin + np.arange(ncell * band)) % tw
        cov = alpha[np.ix_(rows, cols)].mean(0).reshape(ncell, band).mean(1) >= 0.5
        if not cov.any():
            continue
        # runs of opaque square cells (band x band texels)
        d = np.diff(np.concatenate([[0], cov.astype(np.int8), [0]]))
        starts = np.nonzero(d == 1)[0]
        ends = np.nonzero(d == -1)[0]
        for s, e in zip(starts, ends):
            u0, u1 = umin + s * band, umin + e * band
            poly = clip_poly([(u0, v0), (u1, v0), (u1, v1), (u0, v1)], a, b, c)
            if len(poly) < 3:
                continue
            verts = []
            for q in poly:
                w = bary(q, a, b, c)
                p = P[0] * w[0] + P[1] * w[1] + P[2] * w[2]
                n = N[0] * w[0] + N[1] * w[1] + N[2] * w[2]
                verts.append((*p, *n, q[0] / tw, q[1] / th))
            part.add_fan(verts)
            emitted += len(verts) - 2
    return emitted


def foliage_normals(P, N, center, blend):
    """Bend card normals outward from the canopy centre, so foliage shades like a volume."""
    out = P - center
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-6)
    n = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-6)
    # cards are two-sided: use the card normal's side that agrees with the outward direction
    n = n * np.where((n * out).sum(1, keepdims=True) < 0, -1.0, 1.0)
    r = n * (1 - blend) + out * blend
    return r / np.maximum(np.linalg.norm(r, axis=1, keepdims=True), 1e-6)


def write_vegm(path, parts, lo, hi, double_all=False):
    # the renderer culls back faces (GoldSrc winding); foliage cards are seen from both sides,
    # and cut-out clipping doesn't keep the original winding: emit both windings, same vertices
    for p in parts:
        if p.i and not (p.flags & FLAG_FOLIAGE):
            # GoldSrc stores solid meshes front-clockwise; the renderer's static geometry
            # is front-counterclockwise: flip, or trunks show their inside
            t = np.asarray(p.i, np.uint32).reshape(-1, 3)
            p.i = t[:, ::-1].ravel().tolist()
        if (double_all or p.flags & FLAG_FOLIAGE) and p.i:
            t = np.asarray(p.i, np.uint32).reshape(-1, 3)
            p.i = np.concatenate([t, t[:, ::-1]]).ravel().tolist()
    with open(path, 'wb') as f:
        parts = [p for p in parts if p.i]
        f.write(b'VEGM' + struct.pack('<II', 1, len(parts)) + struct.pack('<6f', *lo, *hi))
        for p in parts:
            name = p.texname.encode('ascii', 'replace')[:63]
            f.write(name + b'\0' * (64 - len(name)))
            f.write(struct.pack('<III', p.flags, len(p.v), len(p.i)))
            f.write(np.asarray(p.v, np.float32).tobytes())
            f.write(np.asarray(p.i, np.uint32).tobytes())


def convert(path, outdir, band_world, normal_blend, double_sided=()):
    m = mdl10.Model(path)
    name = os.path.splitext(os.path.basename(path))[0].lower()
    os.makedirs(os.path.join(outdir, 'models'), exist_ok=True)
    os.makedirs(os.path.join(outdir, 'textures'), exist_ok=True)
    lo, hi = m.bounds()

    texnames = {}
    for t in m.textures:
        base = os.path.splitext(t.name)[0].lower().replace(' ', '_')
        tn = f'{name}_{base}'
        texnames[id(t)] = 'veg/' + tn
        rgba = t.rgba()
        if t.masked:
            rgba = dilate_rgba(rgba)
        Image.fromarray(rgba, 'RGBA').save(os.path.join(outdir, 'textures', tn + '.png'))

    # canopy centre: middle of the masked geometry
    masked = [x for x in m.meshes if x.texture.masked]
    if masked:
        allp = np.concatenate([x.positions for x in masked])
        center = (allp.min(0) + allp.max(0)) / 2
    else:
        center = (lo + hi) / 2

    stats = {}
    for variant, vband in (('alpha', 0), ('cut', band_world), ('cutlo', band_world * 3)):
        parts = []
        for mesh in m.meshes:
            t = mesh.texture
            tw, th = t.width, t.height
            P, N, T = mesh.positions, mesh.normals, mesh.uvs
            if t.masked:
                N = foliage_normals(P, N, center, normal_blend)
            if not t.masked or variant == 'alpha':
                part = Part(texnames[id(t)], (FLAG_ALPHA | FLAG_FOLIAGE) if t.masked else 0)
                for tri in mesh.tris:
                    part.add_tri([(*P[k], *N[k], T[k, 0] / tw, T[k, 1] / th) for k in tri])
                parts.append(part)
            else:
                part = Part(texnames[id(t)], FLAG_FOLIAGE)
                alpha = (t.indices != 255).astype(np.float32)
                for tri in mesh.tris:
                    cut_triangle(part, alpha, P[tri], N[tri], T[tri], vband, tw, th)
                parts.append(part)
        write_vegm(os.path.join(outdir, 'models', f'{name}.{variant}.vegm'), parts, lo, hi, name in double_sided)
        stats[variant] = (sum(len(p.i) // 3 for p in parts), sum(len(p.v) for p in parts))
    print(f'{name}: size {np.round(hi - lo).astype(int).tolist()}, ' +
          ', '.join(f'{k} {t} tris/{v} verts' for k, (t, v) in stats.items()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('models', nargs='+')
    ap.add_argument('--band', type=float, default=2.5, help='cut-out row height in world units')
    ap.add_argument('--double-sided', default='see_derewo',
                    help='comma-separated models whose every part is two-sided (authored with flipped faces)')
    ap.add_argument('--normal-blend', type=float, default=0.6, help='bend foliage normals outward (0..1)')
    a = ap.parse_args()
    for p in a.models:
        convert(p, a.out, a.band, a.normal_blend, a.double_sided.split(','))


if __name__ == '__main__':
    main()
