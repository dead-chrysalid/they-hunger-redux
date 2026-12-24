"""Build the fuse: a thick glass tube with two metal caps.

    python tools/inventory/make_fuse.py <HungerRedux folder> <folder for the .obj>

Writes models/items/fuse.glb, and the mesh from which render_items.py makes gfx/inventory/fuse.png and fuse_spin.png:
    blender -b -P tools/inventory/render_items.py -- <folder for the .obj>/render.json
"""
import json
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mobs"))
import build  # noqa: E402
import glb  # noqa: E402
import meshops as mo  # noqa: E402

LENGTH, GLASS, CAP, SIDES = 13.0, 1.9, 2.4, 6


def picture():
    """left half: metal of the caps, right half: glass with the wire in it"""
    r = np.random.default_rng(4)
    a = np.zeros((32, 32, 3))
    n = r.random((16, 16)).repeat(2, 0).repeat(2, 1)
    a[:, :16] = np.array([150, 118, 62]) * (.6 + .5 * n[:, :16, None])
    a[:, 2:4] *= 1.35
    a[:, 13:16] *= .6
    a[:, 16:] = np.array([112, 134, 122]) * (.75 + .3 * n[:, 16:, None])
    a[:, 19:20] = 205, 222, 210                                       # light on the glass
    a[2:30, 25:27] = 70, 40, 24                                       # the wire
    a[14:18, 24:28] = 150, 84, 40
    return np.clip(a, 0, 255).astype(np.uint8)


def mesh():
    """lies along x, on the ground"""
    T, U = [], []
    ring = [(np.cos(t), np.sin(t)) for t in np.arange(SIDES) * 2 * np.pi / SIDES]

    def tube(x0, x1, r, u0, u1, ends):
        for i in range(SIDES):
            (a, b), (c, d) = ring[i], ring[(i + 1) % SIDES]
            q = np.array([(x0, a * r, b * r), (x0, c * r, d * r), (x1, c * r, d * r), (x1, a * r, b * r)])
            w = [(u0, .02), (u1, .02), (u1, .98), (u0, .98)]
            for t in ((0, 2, 1), (0, 3, 2)):
                T.append(q[list(t)]); U.append([w[k] for k in t])
            for x, o in ((x0, -1), (x1, 1)) if ends else ():
                t = np.array([(x, 0, 0), (x, a * r, b * r), (x, c * r, d * r)])[::-o]
                T.append(t); U.append([(.25, .5), (.1, .2), (.4, .2)][::-o])

    h = LENGTH / 2
    tube(-h + 3, h - 3, GLASS, .52, .98, False)
    tube(-h, -h + 3.2, CAP, .02, .48, True)
    tube(h - 3.2, h, CAP, .02, .48, True)
    T = np.array(T) + (0, 0, CAP * .87)
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])                # outwards
    c = T.mean(1) - (0, 0, CAP * .87)
    out = np.where(np.abs(n[:, 0]) > np.linalg.norm(n[:, 1:], axis=1), n[:, 0] * c[:, 0], (n[:, 1:] * c[:, 1:]).sum(1))
    U = np.array(U)
    T[out < 0], U[out < 0] = T[out < 0][:, ::-1], U[out < 0][:, ::-1]
    return T, U


if __name__ == "__main__":
    game, work = sys.argv[1:3]
    T, U = mesh()
    rig, m = build.loose(np.zeros(3), mo.Mesh(T, U, np.zeros(len(T), int), np.ones((len(T), 3, 1))))
    os.makedirs(os.path.join(game, "models", "items"), exist_ok=True)
    glb.export(os.path.join(game, "models", "items", "fuse.glb"), "fuse", rig, {"fuse": [("fuse", m)]}, [("fuse", picture())],
               [build.still()], {"hitboxes": build.box(m)})
    os.makedirs(work, exist_ok=True)
    Image.fromarray(picture()).save(os.path.join(work, "fuse.png"))
    with open(os.path.join(work, "fuse.mtl"), "w") as f:
        f.write("newmtl tex0\nmap_Kd fuse.png\n")
    with open(os.path.join(work, "fuse.obj"), "w") as f:              # flat, with its long side along y
        f.write("mtllib fuse.mtl\nusemtl tex0\n")
        for t, u in zip(T, U):
            for (x, y, z), (s, v) in zip(t, u):
                f.write(f"v {-y:.4f} {x:.4f} {z:.4f}\nvt {s:.4f} {1 - v:.4f}\n")
        for i in range(len(T)):
            f.write("f " + " ".join(f"{3 * i + k}/{3 * i + k}" for k in (1, 2, 3)) + "\n")
    json.dump({"meshes": ".", "output": os.path.abspath(os.path.join(game, "gfx", "inventory")), "icon_size": 192, "frame_size": 160,
               "frames": 36, "columns": 6, "items": [{"name": "fuse", "mesh": "fuse", "metal": .3, "icon_roll": -30}]},
              open(os.path.join(work, "render.json"), "w"))
