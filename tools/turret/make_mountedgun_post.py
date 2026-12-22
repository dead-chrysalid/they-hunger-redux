"""Build the mounted machine gun pedestal shaft (models/mountedgun_post.mdl).

Matches the metal shaft (nm_metal5, ~4x4 units wide) that tower turrets stand on in they41.bsp,
extending 63.5 units down from the gun pivot (origin) to the floor, with a small top collar
and floor baseplate.

usage: python make_mountedgun_post.py
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
STUDIOMDL = "D:/Modding/theyhunger/studiomdl.exe"

# Reuse WAD reader and SMD helpers from make_mountedgun.py
sys.path.insert(0, HERE)
import make_mountedgun as mg


def box_faces(x0, x1, y0, y1, z0, z1, scale=0.03125):
    """Return 6 quads (clockwise from outside, matching GoldSrc BSP winding) with UV coords."""
    # Vertices
    p000 = np.array([x0, y0, z0], dtype=np.float64)
    p100 = np.array([x1, y0, z0], dtype=np.float64)
    p110 = np.array([x1, y1, z0], dtype=np.float64)
    p010 = np.array([x0, y1, z0], dtype=np.float64)
    p001 = np.array([x0, y0, z1], dtype=np.float64)
    p101 = np.array([x1, y0, z1], dtype=np.float64)
    p111 = np.array([x1, y1, z1], dtype=np.float64)
    p011 = np.array([x0, y1, z1], dtype=np.float64)

    w = x1 - x0
    d = y1 - y0
    h = z1 - z0
    sw, sd, sh = w * scale, d * scale, h * scale

    # Each face: (poly_cw, uv_list)
    quads = [
        # +X
        ([p101, p111, p110, p100], [(0, 0), (sd, 0), (sd, sh), (0, sh)]),
        # -X
        ([p011, p001, p000, p010], [(0, 0), (sd, 0), (sd, sh), (0, sh)]),
        # +Y
        ([p111, p011, p010, p110], [(0, 0), (sw, 0), (sw, sh), (0, sh)]),
        # -Y
        ([p001, p101, p100, p000], [(0, 0), (sw, 0), (sw, sh), (0, sh)]),
        # +Z (top)
        ([p011, p111, p101, p001], [(0, 0), (sw, 0), (sw, sd), (0, sd)]),
        # -Z (bottom)
        ([p000, p100, p110, p010], [(0, 0), (sw, 0), (sw, sd), (0, sd)]),
    ]
    out = []
    for poly, uv in quads:
        out.append(dict(poly=poly, uv=uv))
    return out


def main():
    runtime = os.path.join(ROOT, "work", "lighting")
    out_content = os.path.join(ROOT, "repos", "content", "HungerRedux", "models")
    out_runtime = os.path.join(ROOT, "work", "entity-editor", "HungerRedux", "models")
    work = os.path.join(ROOT, "repos", "content", ".workspace", "modelsrc", "mountedgun_post")
    os.makedirs(work, exist_ok=True)

    wads = [os.path.join(runtime, "valve", "halflife.wad")] + [
        os.path.join(runtime, "HungerRedux", w) for w in ("neilm5.wad", "neilm4.wad", "neilm2.wad", "cs_bdog.wad")
    ]
    wads = [w for w in wads if os.path.exists(w)]
    textures = mg.read_wads(wads)

    tex = textures.get("nm_metal5")
    if tex is None:
        raise SystemExit("nm_metal5 not found in WADs")

    mg.bmp8(os.path.join(work, "mountedgun_post.bmp"), tex)

    # Pedestal geometry relative to turret pivot (0, 0, 0), reaching down 63.5 units to floor
    faces = []
    # Main vertical shaft (4.4 x 4.4 units)
    faces.extend(box_faces(-2.2, 2.2, -2.2, 2.2, -63.5, 0.0))
    # Top mounting collar right beneath the gun receiver
    faces.extend(box_faces(-3.6, 3.6, -3.6, 3.6, -4.0, -0.5))
    # Floor mounting plate
    faces.extend(box_faces(-6.0, 6.0, -6.0, 6.0, -63.5, -61.5))

    mg.write_reference(os.path.join(work, "post_ref.smd"), faces, (0, 0, 0), "mountedgun_post.bmp")
    mg.write_anim(os.path.join(work, "post_idle.smd"), [((0, 0, 0), (0, 0, 0))])

    qc_path = os.path.join(work, "mountedgun_post.qc")
    with open(qc_path, "w") as f:
        f.write(
            '$modelname "mountedgun_post.mdl"\n'
            '$cd "."\n'
            '$cdtexture "."\n'
            '$scale 1.0\n'
            '$body "post" "post_ref"\n'
            '$sequence "idle" "post_idle" fps 1 loop\n'
        )

    mg.compile_model(work, "mountedgun_post.qc")

    src = os.path.join(work, "mountedgun_post.mdl")
    for dst_dir in (out_content, out_runtime):
        os.makedirs(dst_dir, exist_ok=True)
        dst = os.path.join(dst_dir, "mountedgun_post.mdl")
        shutil.copy2(src, dst)
        print("wrote", dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
