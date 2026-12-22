"""Builds the enemy models:   python build.py [name ...] [--out DIR]

For each enemy writes <name>.glb and <name>_parts.glb (plus executioner_axe.glb) into the content repo.
"""
import argparse
import concurrent.futures as cf
import importlib
import os

import numpy as np

import glb
import meshops as mo
import rig as rg
from source import CONTENT

ALL = ("fatty", "executioner", "dog", "mosquito")
OUT = os.path.join(CONTENT, "HungerRedux", "models", "characters", "enemies")
UNITS = "game units and axes: inches, X forward, Y left, Z up; hitboxes and attachments in joint space"


def loose(rig_origin, mesh):
    """a rigid one-joint copy of a mesh, centred on its origin"""
    r = rg.Rig()
    r.add("dismemberment_root", None, (0, 0, 0), basis=np.eye(3))
    return r, mo.Mesh(mesh.pos - rig_origin, mesh.uv, mesh.tex, np.ones((len(mesh), 3, 1)))


def box(mesh):
    p = mesh.pos.reshape(-1, 3)
    return [{"joint": "dismemberment_root", "group": 0, "min": glb.r4(p.min(0)), "max": glb.r4(p.max(0))}]


def still():
    r = rg.Rig()
    r.add("dismemberment_root", None, (0, 0, 0), basis=np.eye(3))
    return rg.Clip("idle", [r.bind_local()] * 2, 10, True, "ACT_IDLE")


def build(name, out):
    mod = importlib.import_module(name)
    a = mod.build()
    mod.animate(a)
    mod.finish(a)
    r = a.rig
    lo, hi = np.full(3, 1e9), np.full(3, -1e9)
    allpos = np.concatenate([m.pos.reshape(-1, 3) for g in a.groups.values() for _, m in g if m is not None])
    lo, hi = np.minimum(lo, allpos.min(0)), np.maximum(hi, allpos.max(0))
    info = {
        "units": UNITS, "eye": glb.r4(a.eye), "hull": [glb.r4(a.hull[0]), glb.r4(a.hull[1])], "bounds": [glb.r4(lo), glb.r4(hi)],
        "hitboxes": [{"joint": j, "group": g, "min": glb.r4(b0), "max": glb.r4(b1)} for j, g, b0, b1 in a.hitboxes],
        "attachments": [{"name": n, "joint": j, "position": glb.r4(p)} for n, j, p in a.attachments],
        "controllers": a.controllers, "springs": a.springs, "masks": a.masks,
        "gore": {"parts_model": f"models/characters/enemies/{name}_parts.glb",
                 "parts": [{"bodygroup": p["name"], "hitgroup": p["group"], "joint": p["joint"], "joints": p["joints"],
                            "stump_joint": p["stump"], "point": glb.r4(p["point"]), "normal": glb.r4(p["normal"])} for p in a.parts]}}
    glb.export(os.path.join(out, name + ".glb"), name, r, a.groups, a.textures, a.clips, {k: v for k, v in info.items() if v}, a.mesh)
    groups, boxes = {}, []
    for p in a.parts:
        rr, m = loose(p["point"], p["piece"])
        groups[p["name"].replace("dm_", "part_")] = [("blank", None), (name, m)]
        boxes.append(m)
    b = boxes[0]
    for m in boxes[1:]:
        b = b + m
    glb.export(os.path.join(out, name + "_parts.glb"), name + "_parts", rr, groups, a.textures, [still()], {"hitboxes": box(b)})
    if hasattr(a, "weapon"):
        rr, m = loose(a.weapon_origin, a.weapon)
        glb.export(os.path.join(out, name + "_axe.glb"), name + "_axe", rr, {"axe": [("axe", m)]}, a.textures, [still()], {"hitboxes": box(m)})
    return a


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("names", nargs="*"); ap.add_argument("--out", default=OUT)
    o = ap.parse_args()
    os.makedirs(o.out, exist_ok=True)
    with cf.ProcessPoolExecutor(4) as ex:
        for f in [ex.submit(build, n, o.out) for n in (o.names or ALL)]:
            f.result()
