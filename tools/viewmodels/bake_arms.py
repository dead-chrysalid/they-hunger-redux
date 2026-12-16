"""Compile a hand-fitted arms mesh (from blend_baked.py) into a converted weapon.

The weapon loses its arms_* bones (so the renderer does not merge v_arms.mdl onto
it) and gains an "arms" bodypart skinned straight to its own bones.
"""

from __future__ import annotations

import json
import os

import numpy as np

import goldsrc_mdl as g
import rig_arms


def bake(built: str, mesh_json: str, arms_mdl: str, outdir: str, modelname: str, studiomdl: str) -> str:
    m = g.read_mdl(built)
    arms = g.read_mdl(arms_mdl)
    nb = next(i for i, b in enumerate(m.bones) if b.name.startswith("arms_"))
    m.bones = m.bones[:nb]
    for seq in m.sequences:
        seq.frames = [[list(p[:nb]) for p in frames] for frames in seq.frames]
    m.attachments = [a for a in m.attachments if a.bone < nb]
    m.hitboxes = [h for h in m.hitboxes if h.bone < nb]
    m.controllers = [c for c in m.controllers if c.bone < nb]
    for bp in m.bodyparts:
        for sm in bp.models:
            for me in sm.meshes:
                me.triangles = [t for t in me.triangles if all(v.bone < nb for v in t)]
            sm.meshes = [me for me in sm.meshes if me.triangles]

    # textures of the arms, as new skinrefs in every family
    names = {}
    for tex in arms.textures:
        names[tex.name] = len(m.textures)
        m.textures.append(tex)
    base_ref = len(m.skinfamilies[0])
    order = list(names)
    for fam in m.skinfamilies:
        fam.extend(names[n] for n in order)

    world = m.world_transforms(m.bind_pose())
    inv = [np.linalg.inv(w) for w in world]
    bidx = {b.name: i for i, b in enumerate(m.bones)}
    meshes = {}
    data = json.load(open(mesh_json, encoding="utf-8"))
    for t in data["triangles"]:
        tex = arms.textures[[x.name for x in arms.textures].index(t["texture"])]
        tri = []
        for c in t["corners"]:
            b = bidx[c[8]]
            p = inv[b] @ np.array([*c[0:3], 1.0])
            n = inv[b][:3, :3] @ np.array(c[3:6])
            n /= max(np.linalg.norm(n), 1e-9)
            s = int(round(c[6] * tex.width))
            tt = int(round((1.0 - c[7]) * tex.height))
            tri.append(g.Vertex(b, tuple(p[:3]), b, tuple(n), s, tt))
        meshes.setdefault(t["texture"], []).append(tuple(tri))
    sub = g.SubModel("arms", [g.Mesh(base_ref + order.index(k), v) for k, v in meshes.items()])
    m.bodyparts.append(g.BodyPart("arms", 1, [sub]))
    return rig_arms._write_and_compile(m, outdir, modelname, studiomdl)
