"""Build the first aid kit world model (a chipped enamel tin with a red cross).

    python tools/inventory/make_medkit.py <content repo root> [--studiomdl path]

Writes HungerRedux/models/weapons/world/w_medkit.mdl in the content repo; the
inventory icon and turntable are rendered from it by render_items.py
(models.json entry "i_medkit"). Units are roughly inches: 14 x 9 x 6.6.
"""

from __future__ import annotations

import argparse
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "viewmodels"))
import goldsrc_mdl as g  # noqa: E402

TEX = 256
# atlas regions (x0, y0, x1, y1) in pixels
R_LID_TOP = (0, 0, 128, 128)
R_ENAMEL = (128, 0, 256, 128)
R_LABEL = (0, 128, 128, 192)
R_METAL = (128, 128, 256, 192)
R_DARK = (0, 192, 128, 256)
R_ENAMEL_LOW = (128, 192, 256, 256)  # sides near the floor: grime


def noise(h, w, scale, seed):
    rng = np.random.default_rng(seed)
    small = rng.random((max(2, h // scale), max(2, w // scale)))
    return np.array(Image.fromarray((small * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) / 255


def enamel(h, w, seed, grime_bottom=0.0):
    base = np.array([214, 208, 190], np.float32) * (0.9 + 0.1 * noise(h, w, 8, seed)[..., None])
    base += 10 * (noise(h, w, 1, seed + 1)[..., None] - 0.5)
    # chips: dark iron with a rust rim
    chips = noise(h, w, 5, seed + 2) * 0.7 + noise(h, w, 2, seed + 5) * 0.3
    rim = (chips > 0.80) & (chips <= 0.84)
    hole = chips > 0.84
    base[rim] = base[rim] * 0.55 + np.array([120, 60, 25]) * 0.45
    base[hole] = np.array([45, 40, 38]) * (0.8 + 0.4 * noise(h, w, 1, seed + 3)[hole][..., None])
    # yellowed grime streaks running down
    streak = np.array(Image.fromarray((noise(h, w, 1, seed + 4) * 255).astype(np.uint8)).resize((w, h // 8 or 1)).resize((w, h), Image.BICUBIC), np.float32) / 255
    base *= (1 - 0.10 * streak[..., None])
    if grime_bottom:
        ramp = np.linspace(0, 1, h)[:, None, None] ** 2
        base = base * (1 - grime_bottom * ramp) + np.array([70, 60, 45]) * grime_bottom * ramp * 0.6
    return base


def cross(img, cx, cy, size, color, seed):
    d = ImageDraw.Draw(img)
    a = size * 0.28
    d.rectangle([cx - a, cy - size, cx + a, cy + size], fill=color)
    d.rectangle([cx - size, cy - a, cx + size, cy + a], fill=color)
    # worn: punch a few chips through the paint
    arr = np.array(img).astype(np.float32)
    worn = noise(arr.shape[0], arr.shape[1], 2, seed) > 0.8
    mask = np.zeros(arr.shape[:2], bool)
    mask[int(cy - size):int(cy + size), int(cx - size):int(cx + size)] = True
    red = (arr[..., 0] > 120) & (arr[..., 1] < 90)
    arr[worn & mask & red] = arr[worn & mask & red] * 0.5 + np.array([205, 198, 180]) * 0.5
    return Image.fromarray(arr.clip(0, 255).astype(np.uint8))


def build_texture(font_path):
    atlas = np.zeros((TEX, TEX, 3), np.float32)

    def put(region, arr):
        x0, y0, x1, y1 = region
        atlas[y0:y1, x0:x1] = arr

    top = Image.fromarray(enamel(128, 128, 10).clip(0, 255).astype(np.uint8))
    top = cross(top, 64, 64, 30, (168, 22, 20), 11)
    put(R_LID_TOP, np.array(top, np.float32))
    put(R_ENAMEL, enamel(128, 128, 20))
    put(R_ENAMEL_LOW, enamel(64, 128, 30, grime_bottom=0.6))
    # paper label: "FIRST AID" with a small cross, foxed and torn at a corner
    label = Image.fromarray(enamel(64, 128, 40).clip(0, 255).astype(np.uint8))
    d = ImageDraw.Draw(label)
    paper = np.array([226, 214, 178]) * 1.0
    d.rectangle([14, 10, 113, 54], fill=tuple(int(x) for x in paper))
    d.rectangle([16, 12, 111, 52], outline=(120, 30, 26), width=2)
    try:
        font = ImageFont.truetype(font_path, 15)
    except OSError:
        font = ImageFont.load_default()
    d.text((64, 26), "FIRST AID", fill=(40, 34, 30), font=font, anchor="mm")
    small = ImageFont.truetype(font_path, 8) if os.path.exists(font_path) else font
    d.text((64, 42), "KEEP CLEAN AND DRY", fill=(90, 70, 55), font=small, anchor="mm")
    arr = np.array(label, np.float32)
    fox = noise(64, 128, 4, 41)
    arr[10:55, 14:114] *= (0.82 + 0.18 * fox[10:55, 14:114, None])
    arr[44:55, 98:114] = enamel(64, 128, 42)[44:55, 98:114]  # torn corner
    put(R_LABEL, arr)
    # metal: dull nickel with dark pitting
    m = np.array([150, 146, 136], np.float32) * (0.75 + 0.3 * noise(64, 128, 2, 50)[..., None])
    m[noise(64, 128, 1, 51) > 0.86] *= 0.5
    put(R_METAL, m)
    put(R_DARK, np.array([38, 34, 30], np.float32) * (0.8 + 0.4 * noise(64, 128, 3, 60)[..., None]))
    img = Image.fromarray(atlas.clip(0, 255).astype(np.uint8)).quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = img.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    return g.Texture("medkit.bmp", 0, TEX, TEX, bytes(np.array(img, np.uint8).ravel()), bytes(pal))


class Mesh:
    def __init__(self):
        self.tris = []  # (p, n, (s, t)) x3, pixel uv

    def poly(self, pts, region, inside, uv_axes=None):
        """Flat polygon (fan), facing away from `inside`, planar-mapped into `region`."""
        P = [np.array(p, float) for p in pts]
        n = np.cross(P[1] - P[0], P[2] - P[0])
        if np.linalg.norm(n) < 1e-9:
            n = np.cross(P[2] - P[0], P[3] - P[0])
        n /= np.linalg.norm(n)
        if np.dot(n, np.mean(P, axis=0) - np.array(inside, float)) < 0:
            P, n = P[::-1], -n
        # planar mapping: the two axes most in the plane
        if uv_axes is None:
            order = np.argsort(np.abs(n))
            uv_axes = (order[1], order[0]) if order[1] < order[0] else (order[0], order[1])
        a, b = uv_axes
        x0, y0, x1, y1 = region
        self.tris_uv(P, n, a, b, x0, y0, x1, y1)

    def tris_uv(self, P, n, a, b, x0, y0, x1, y1):
        us = [p[a] for p in P]
        vs = [p[b] for p in P]
        lo_u, hi_u, lo_v, hi_v = min(us), max(us), min(vs), max(vs)
        su, sv = max(hi_u - lo_u, 1e-6), max(hi_v - lo_v, 1e-6)

        def uv(p):  # fill the region (faces are stretched, not cropped)
            s = x0 + 0.5 + (p[a] - lo_u) / su * (x1 - x0 - 1)
            t = y1 - 0.5 - (p[b] - lo_v) / sv * (y1 - y0 - 1)
            return (s, t)

        for i in range(1, len(P) - 1):
            self.tris.append([(P[0], n, uv(P[0])), (P[i], n, uv(P[i])), (P[i + 1], n, uv(P[i + 1]))])


def chamfer_box(mesh, lo, hi, c, regions, top_region=None, front_region=None):
    """Box with every edge chamfered by c. regions: side, bottom; optional top/front (-y)."""
    lo, hi = np.array(lo, float), np.array(hi, float)
    ctr, h = (lo + hi) / 2, (hi - lo) / 2

    def pt(full_axis, signs):
        p = np.empty(3)
        for i in range(3):
            p[i] = ctr[i] + signs[i] * (h[i] if i == full_axis else h[i] - c)
        return p

    side, bottom = regions
    for ax in range(3):
        for s in (-1, 1):
            o = [i for i in range(3) if i != ax]
            quad = []
            for su, sv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                signs = [0, 0, 0]
                signs[ax], signs[o[0]], signs[o[1]] = s, su, sv
                quad.append(pt(ax, signs))
            if ax == 2 and s > 0 and top_region:
                reg = top_region
            elif ax == 1 and s < 0 and front_region:
                reg = front_region
            elif ax == 2 and s < 0:
                reg = bottom
            else:
                reg = side
            mesh.poly(quad, reg, ctr)
    # edge strips
    for i in range(3):
        for j in range(i + 1, 3):
            k = 3 - i - j
            for si in (-1, 1):
                for sj in (-1, 1):
                    q = []
                    for full, sk in ((i, -1), (i, 1), (j, 1), (j, -1)):
                        signs = [0, 0, 0]
                        signs[i], signs[j], signs[k] = si, sj, sk
                        q.append(pt(full, signs))
                    mesh.poly(q, side, ctr)
    # corners
    for sx in (-1, 1):
        for sy in (-1, 1):
            for sz in (-1, 1):
                mesh.poly([pt(a, (sx, sy, sz)) for a in range(3)], side, ctr)


def cylinder_x(mesh, center, radius, length, region, sides=8):
    cx, cy, cz = center
    ring = [(cy + radius * math.cos(2 * math.pi * k / sides), cz + radius * math.sin(2 * math.pi * k / sides)) for k in range(sides)]
    x0, x1 = cx - length / 2, cx + length / 2
    for k in range(sides):
        (y0, z0), (y1, z1) = ring[k], ring[(k + 1) % sides]
        mesh.poly([(x0, y0, z0), (x1, y0, z0), (x1, y1, z1), (x0, y1, z1)], region, center)
    for x in (x0, x1):
        mesh.poly([(x, y, z) for y, z in ring], region, (cx, cy, cz))


def build_mesh():
    m = Mesh()
    W, D = 14.0, 8.6
    body_h, lid_h = 4.4, 2.1
    side_regions = (R_ENAMEL, R_DARK)
    # body (front = -y) with its label
    chamfer_box(m, (-W / 2, -D / 2, 0), (W / 2, D / 2, body_h), 0.3, (R_ENAMEL_LOW, R_DARK), front_region=R_ENAMEL_LOW)
    # paper label slightly proud of the front
    lw, lh = 6.4, 3.2
    y = -D / 2 - 0.03
    m.poly([(-lw / 2, y, 0.6), (lw / 2, y, 0.6), (lw / 2, y, 0.6 + lh), (-lw / 2, y, 0.6 + lh)], R_LABEL, (0, 0, 2), uv_axes=(0, 2))
    # seam trim (metal band) where the lid closes
    chamfer_box(m, (-W / 2 - 0.12, -D / 2 - 0.12, body_h - 0.25), (W / 2 + 0.12, D / 2 + 0.12, body_h + 0.05), 0.08, (R_METAL, R_METAL))
    # lid: overhangs the body, chamfered more, red cross on top
    o = 0.3
    chamfer_box(m, (-W / 2 - o, -D / 2 - o, body_h + 0.05), (W / 2 + o, D / 2 + o, body_h + lid_h), 0.55, side_regions, top_region=R_LID_TOP)
    # latches on the front: a plate on the body, a lever over the lid lip
    for x in (-4.2, 4.2):
        chamfer_box(m, (x - 0.7, -D / 2 - 0.22, body_h - 1.3), (x + 0.7, -D / 2 + 0.02, body_h + 0.1), 0.08, (R_METAL, R_METAL))
        chamfer_box(m, (x - 0.5, -D / 2 - o - 0.35, body_h + 0.05), (x + 0.5, -D / 2 - o + 0.02, body_h + 0.85), 0.1, (R_METAL, R_METAL))
        cylinder_x(m, (x, -D / 2 - 0.3, body_h - 0.15), 0.18, 1.1, R_METAL, 6)
    # hinges at the back
    for x in (-4.6, 4.6):
        cylinder_x(m, (x, D / 2 + o + 0.05, body_h + 0.05), 0.32, 2.2, R_METAL)
    # a dent in the lid would be nice; low-poly charm instead: a slightly raised lid centre plate
    return m


def write(model_dir, mesh, tex, studiomdl, out_path):
    os.makedirs(model_dir, exist_ok=True)
    g.write_bmp(os.path.join(model_dir, "medkit.bmp"), tex)
    bone = g.Bone("root", -1, 0, [-1] * 6, [0, 0, 0, 0, 0, 0], [1] * 6)
    with open(os.path.join(model_dir, "ref.smd"), "w", newline="\n") as f:
        g.write_skeleton(f, [bone], [[(0, 0, 0, 0, 0, 0)]])
        f.write("triangles\n")
        for tri in mesh.tris:
            f.write("medkit.bmp\n")
            for p, n, (s, t) in tri:
                f.write("0 " + " ".join(g._fmt(x) for x in (*p, *n)) + f" {g._fmt(s / TEX)} {g._fmt(1 - t / TEX)}\n")
        f.write("end\n")
    g.write_animation_smd(os.path.join(model_dir, "idle.smd"), [bone], [[(0, 0, 0, 0, 0, 0)]])
    qc = ['$modelname "w_medkit.mdl"', '$cd "."', '$cdtexture "."', "$scale 1.0",
          '$body "body" "ref"', '$sequence "idle" "idle" fps 1 loop']
    open(os.path.join(model_dir, "model.qc"), "w", newline="\n").write("\n".join(qc) + "\n")
    r = subprocess.run([studiomdl, "model.qc"], cwd=model_dir, capture_output=True, text=True)
    built = os.path.join(model_dir, "w_medkit.mdl")
    if not os.path.exists(built):
        raise SystemExit(f"studiomdl failed:\n{r.stdout[-2000:]}")
    os.replace(built, out_path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("content")
    ap.add_argument("--studiomdl", default="D:/Modding/theyhunger/studiomdl.exe")
    a = ap.parse_args()
    font = os.path.join(a.content, "HungerRedux/resource/fonts/FiraSans-Regular.ttf")
    tex = build_texture(font)
    mesh = build_mesh()
    work = os.path.join(a.content, ".workspace/modelsrc/inventory/build/medkit")
    out = os.path.join(a.content, "HungerRedux/models/weapons/world/w_medkit.mdl")
    write(work, mesh, tex, a.studiomdl, out)
    print(f"w_medkit.mdl: {len(mesh.tris)} triangles")


if __name__ == "__main__":
    main()
