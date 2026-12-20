"""Build the mounted machine gun studio models from the they41 tower gun brush.

The player turrets (func_tank with "can control") are brush models. They are
rebuilt here as studio models so the gun can be shown in first person
(v_mountedgun.mdl) and so every mounted gun looks the same in the world
(mountedgun.mdl, used on they16 where the brush is a rocket launcher).

The brush faces tile their WAD textures, which studio models can't do, so every
face is baked into one atlas (per-face rectangles sampled from the tiled
texture), quantized to one 256-colour palette.

usage: python make_mountedgun.py [--bsp they41.bsp] [--model 22] [--out models_dir]
"""

from __future__ import annotations

import argparse
import math
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
STUDIOMDL = "D:/Modding/theyhunger/studiomdl.exe"

# first-person placement: gun pivot relative to the eye (x forward, y left, z up)
VIEW_OFFSET = (30.0, 0.0, -17.0)
TEXEL_SCALE = 2  # atlas texels per source texel (sharper bake)


# ---------------------------------------------------------------- BSP / WAD


def read_bsp(path):
    d = open(path, "rb").read()
    lumps = [struct.unpack_from("<ii", d, 4 + 8 * i) for i in range(15)]

    def lump(i):
        o, l = lumps[i]
        return d[o:o + l]

    planes_unused = lump(1)
    tex = lump(2)
    verts = np.frombuffer(lump(3), dtype="<f4").reshape(-1, 3)
    texinfo = lump(6)
    faces = lump(7)
    edges = np.frombuffer(lump(12), dtype="<u2").reshape(-1, 2)
    surfedges = np.frombuffer(lump(13), dtype="<i4")
    models = lump(14)
    n = struct.unpack_from("<i", tex, 0)[0]
    offs = struct.unpack_from("<%di" % n, tex, 4)
    texnames = []
    for o in offs:
        texnames.append(tex[o:o + 16].split(b"\0")[0].decode().lower() if o >= 0 else "")
    return dict(verts=verts, texinfo=texinfo, faces=faces, edges=edges, surfedges=surfedges,
                models=models, texnames=texnames)


def model_faces(bsp, model):
    first, count = struct.unpack_from("<ii", bsp["models"], 64 * model + 56)
    out = []
    for f in range(first, first + count):
        plane, side, firstedge, numedges, ti = struct.unpack_from("<HHiHH", bsp["faces"], 20 * f)
        poly = []
        for e in range(firstedge, firstedge + numedges):
            se = int(bsp["surfedges"][e])
            v = bsp["edges"][se][0] if se >= 0 else bsp["edges"][-se][1]
            poly.append(bsp["verts"][v].astype(np.float64))
        vals = struct.unpack_from("<8f2i", bsp["texinfo"], 40 * ti)
        s = np.array(vals[0:3]), vals[3]
        t = np.array(vals[4:7]), vals[7]
        name = bsp["texnames"][vals[8]]
        out.append(dict(poly=poly, s=s, t=t, tex=name))
    return out


def read_wads(paths):
    textures = {}
    for path in paths:
        d = open(path, "rb").read()
        magic, count, diroff = struct.unpack_from("<4sii", d, 0)
        for i in range(count):
            filepos, disksize, size, typ, comp, pad1, pad2, name = struct.unpack_from("<iiibbbb16s", d, diroff + 32 * i)
            if typ != 0x43:
                continue
            name = name.split(b"\0")[0].decode().lower()
            if name in textures:
                continue
            w, h = struct.unpack_from("<II", d, filepos + 16)
            o0 = struct.unpack_from("<I", d, filepos + 24)[0]
            pix = np.frombuffer(d, dtype=np.uint8, count=w * h, offset=filepos + o0).reshape(h, w)
            pal_off = filepos + o0 + w * h + (w * h) // 4 + (w * h) // 16 + (w * h) // 64 + 2
            pal = np.frombuffer(d, dtype=np.uint8, count=768, offset=pal_off).reshape(256, 3)
            textures[name] = pal[pix]  # RGB
    return textures


# ---------------------------------------------------------------- atlas


def bake_atlas(faces, textures):
    rects = []
    for face in faces:
        img = textures.get(face["tex"])
        if img is None:
            raise SystemExit("texture %s not found in the WADs" % face["tex"])
        st = [(float(np.dot(v, face["s"][0]) + face["s"][1]), float(np.dot(v, face["t"][0]) + face["t"][1]))
              for v in face["poly"]]
        smin = math.floor(min(p[0] for p in st)) - 1
        tmin = math.floor(min(p[1] for p in st)) - 1
        smax = math.ceil(max(p[0] for p in st)) + 1
        tmax = math.ceil(max(p[1] for p in st)) + 1
        face["st"] = st
        face["origin_st"] = (smin, tmin)
        rects.append((face, (smax - smin) * TEXEL_SCALE, (tmax - tmin) * TEXEL_SCALE))
    # shelf pack, tallest first
    order = sorted(range(len(rects)), key=lambda i: -rects[i][2])
    width = 256
    while True:
        x = y = shelf = 0
        placed = {}
        for i in order:
            _, w, h = rects[i]
            if w > width:
                break
            if x + w > width:
                x, y, shelf = 0, y + shelf, 0
            placed[i] = (x, y)
            x += w
            shelf = max(shelf, h)
        if len(placed) == len(rects):
            height = y + shelf
            break
        width *= 2
    height = 1 << max(3, math.ceil(math.log2(max(height, 8))))
    atlas = np.zeros((height, width, 3), dtype=np.uint8)
    for i, (face, w, h) in enumerate(rects):
        ox, oy = placed[i]
        img = textures[face["tex"]]
        th, tw = img.shape[:2]
        smin, tmin = face["origin_st"]
        ys, xs = np.mgrid[0:h, 0:w]
        ss = (smin + (xs + 0.5) / TEXEL_SCALE).astype(np.int64) % tw
        tt = (tmin + (ys + 0.5) / TEXEL_SCALE).astype(np.int64) % th
        atlas[oy:oy + h, ox:ox + w] = img[tt, ss]
        face["uv"] = [((ox + (s - smin) * TEXEL_SCALE) / width, (oy + (t - tmin) * TEXEL_SCALE) / height)
                      for s, t in face["st"]]
    return atlas


# ---------------------------------------------------------------- SMD / QC


def to_smd(v):
    """studiomdl turns the root bone 90 degrees about Z: author everything turned back."""
    return (v[1], -v[0], v[2])


def rot_to_smd(r):
    return (r[1], -r[0], r[2])


def fmt(v):
    return ("%.6f" % v).rstrip("0").rstrip(".") if abs(v) > 1e-7 else "0"


def write_reference(path, faces, offset, texture):
    with open(path, "w") as f:
        f.write("version 1\nnodes\n0 \"gun\" -1\nend\nskeleton\ntime 0\n0 0 0 0 0 0 0\nend\ntriangles\n")
        for face in faces:
            poly = [p + np.array(offset) for p in face["poly"]]
            uv = face["uv"]
            e1 = poly[1] - poly[0]
            normal = None
            for k in range(2, len(poly)):
                n = np.cross(poly[k] - poly[0], e1)  # GoldSrc faces wind clockwise
                if np.linalg.norm(n) > 1e-6:
                    normal = n / np.linalg.norm(n)
                    break
            if normal is None:
                continue
            for k in range(1, len(poly) - 1):
                f.write(texture + "\n")
                # studiomdl wants counter-clockwise: reverse the BSP order
                for idx in (0, k + 1, k):
                    v = to_smd(poly[idx])
                    nrm = to_smd(normal)
                    u, t = uv[idx]
                    f.write("0 %s %s %s %s %s %s %s %s\n" % (fmt(v[0]), fmt(v[1]), fmt(v[2]),
                            fmt(nrm[0]), fmt(nrm[1]), fmt(nrm[2]), fmt(u), fmt(1.0 - t)))
        f.write("end\n")


def write_anim(path, frames):
    with open(path, "w") as f:
        f.write("version 1\nnodes\n0 \"gun\" -1\nend\nskeleton\n")
        for i, (pos, rot) in enumerate(frames):
            pos, rot = to_smd(pos), rot_to_smd(rot)
            f.write("time %d\n0 %s %s %s %s %s %s\n" % (i, *(fmt(x) for x in pos), *(fmt(x) for x in rot)))
        f.write("end\n")


def bmp8(path, atlas):
    img = Image.fromarray(atlas, "RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    img.save(path)


def compile_model(work, qc):
    r = subprocess.run([STUDIOMDL, qc], cwd=work, capture_output=True, text=True)
    log = r.stdout + r.stderr
    open(os.path.join(work, os.path.splitext(qc)[0] + ".log"), "w").write(log)
    if r.returncode != 0 or "error" in log.lower():
        print(log)
        raise SystemExit("studiomdl failed for " + qc)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runtime", default=os.path.join(ROOT, "work", "lighting"))
    ap.add_argument("--bsp", default=None)
    ap.add_argument("--model", type=int, default=22)
    ap.add_argument("--out", default=os.path.join(ROOT, "repos", "content", "HungerRedux", "models"))
    ap.add_argument("--work", default=os.path.join(ROOT, "repos", "content", ".workspace", "modelsrc", "mountedgun"))
    args = ap.parse_args()
    bsp_path = args.bsp or os.path.join(args.runtime, "HungerRedux", "maps", "they41.bsp")
    wads = [os.path.join(args.runtime, "valve", "halflife.wad")] + [
        os.path.join(args.runtime, "HungerRedux", w) for w in ("neilm5.wad", "neilm4.wad", "neilm2.wad", "cs_bdog.wad")]
    wads = [w for w in wads if os.path.exists(w)]

    bsp = read_bsp(bsp_path)
    faces = model_faces(bsp, args.model)
    textures = read_wads(wads)
    atlas = bake_atlas(faces, textures)
    os.makedirs(args.work, exist_ok=True)
    bmp8(os.path.join(args.work, "mountedgun.bmp"), atlas)

    pts = np.array([p for face in faces for p in face["poly"]])
    front = pts[:, 0].max()
    tip = pts[pts[:, 0] > front - 1.0]
    muzzle = (front + 2.0, float(tip[:, 1].mean()), float(tip[:, 2].mean()))
    print("mounted gun: %d faces, bounds %s .. %s, muzzle %s, atlas %dx%d" % (
        len(faces), pts.min(0).round(1), pts.max(0).round(1), muzzle, atlas.shape[1], atlas.shape[0]))

    # world model: pivot at the origin, as the brush
    write_reference(os.path.join(args.work, "world_ref.smd"), faces, (0, 0, 0), "mountedgun.bmp")
    write_anim(os.path.join(args.work, "world_idle.smd"), [((0, 0, 0), (0, 0, 0))])
    open(os.path.join(args.work, "mountedgun.qc"), "w").write(f"""$modelname "mountedgun.mdl"
$cd "."
$cdtexture "."
$scale 1.0
$body "gun" "world_ref"
$attachment 0 "gun" {fmt(muzzle[1])} {fmt(-muzzle[0])} {fmt(muzzle[2])}
$sequence "idle" "world_idle" fps 1 loop
""")

    # first-person model: pivot in front of and below the eye
    ox, oy, oz = VIEW_OFFSET
    write_reference(os.path.join(args.work, "view_ref.smd"), faces, VIEW_OFFSET, "mountedgun.bmp")
    rest = ((0, 0, 0), (0, 0, 0))
    write_anim(os.path.join(args.work, "view_idle.smd"), [rest])
    # fire: a hard shove back with the muzzle climbing, settling in ~0.1 s
    kick = [(-2.6, 0.035), (-1.7, 0.022), (-0.9, 0.011), (-0.35, 0.004), (0.0, 0.0)]
    write_anim(os.path.join(args.work, "view_fire.smd"),
               [((x, 0, 0), (0, -p, 0)) for x, p in kick])
    # draw: the gun swings up into the hands
    draw = []
    for i in range(9):
        k = 1.0 - (i / 8.0)
        k = k * k * (3 - 2 * k)
        draw.append(((-6.0 * k, 0, -9.0 * k), (0, 0.5 * k, 0)))
    write_anim(os.path.join(args.work, "view_draw.smd"), draw)
    write_anim(os.path.join(args.work, "view_holster.smd"), list(reversed(draw)))
    open(os.path.join(args.work, "v_mountedgun.qc"), "w").write(f"""$modelname "v_mountedgun.mdl"
$cd "."
$cdtexture "."
$scale 1.0
$body "gun" "view_ref"
$attachment 0 "gun" {fmt(muzzle[1] + oy)} {fmt(-(muzzle[0] + ox))} {fmt(muzzle[2] + oz)}
$sequence "idle" "view_idle" fps 1 loop
$sequence "fire" "view_fire" fps 40 {{ event 5001 0 "21" }}
$sequence "draw" "view_draw" fps 30
$sequence "holster" "view_holster" fps 30
""")

    compile_model(args.work, "mountedgun.qc")
    compile_model(args.work, "v_mountedgun.qc")
    os.makedirs(args.out, exist_ok=True)
    for name in ("mountedgun.mdl", "v_mountedgun.mdl"):
        src = os.path.join(args.work, name)
        dst = os.path.join(args.out, name)
        with open(src, "rb") as a, open(dst, "wb") as b:
            b.write(a.read())
        print("wrote", dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
