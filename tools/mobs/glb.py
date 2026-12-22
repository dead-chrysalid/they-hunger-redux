"""Writes an Asset as a standard .glb (glTF 2.0, metres, Y up, +Z forward). Any glTF viewer opens it;
what only the game understands lives in `extras`. See docs in the engine: Documentation/skeletal-animation.md"""
import io
import json
import struct

import numpy as np
from PIL import Image

import meshops as mo
import rig as rg

M = 0.0254                       # one game unit is an inch


def vec(p):
    """game (X forward, Y left, Z up) -> glTF (Z forward, X left, Y up)"""
    p = np.asarray(p, float)
    return p[..., [1, 2, 0]]


def quat(q):
    q = np.asarray(q, float)
    return q[..., [1, 2, 0, 3]]


def mat(T):
    """4x4 game -> glTF, translation in metres"""
    C = np.zeros((4, 4))
    C[0, 1] = C[1, 2] = C[2, 0] = C[3, 3] = 1
    R = C @ T @ C.T
    R[:3, 3] *= M
    return R


class Writer:
    def __init__(self):
        self.bin = bytearray()
        self.j = {"asset": {"version": "2.0", "generator": "They Hunger Redux tools/mobs"}, "buffers": [{}], "bufferViews": [],
                  "accessors": [], "nodes": [], "scenes": [{"nodes": []}], "scene": 0, "meshes": [], "skins": [],
                  "materials": [], "textures": [], "images": [], "samplers": [{"magFilter": 9729, "minFilter": 9987}],
                  "animations": []}

    def view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        v = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)}
        if target:
            v["target"] = target
        self.bin += data
        self.j["bufferViews"].append(v)
        return len(self.j["bufferViews"]) - 1

    def accessor(self, a, kind, target=None, minmax=False):
        a = np.ascontiguousarray(a)
        ct = {np.dtype("float32"): 5126, np.dtype("uint16"): 5123, np.dtype("uint8"): 5121, np.dtype("uint32"): 5125}[a.dtype]
        d = {"bufferView": self.view(a.tobytes(), target), "componentType": ct, "count": len(a), "type": kind}
        if minmax:
            lo, hi = np.atleast_2d(a.reshape(len(a), -1)).min(0), a.reshape(len(a), -1).max(0)
            d["min"], d["max"] = [float(x) for x in lo], [float(x) for x in hi]
        self.j["accessors"].append(d)
        return len(self.j["accessors"]) - 1

    def save(self, path):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["buffers"][0]["byteLength"] = len(self.bin)
        self.j = {k: v for k, v in self.j.items() if v != []}
        js = json.dumps(self.j, separators=(",", ":")).encode()
        js += b" " * (-len(js) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(self.bin)))
            f.write(struct.pack("<I4s", len(js), b"JSON") + js)
            f.write(struct.pack("<I4s", len(self.bin), b"BIN\0") + bytes(self.bin))


def reduce_keys(t, v, err, tol):
    """indices of the keys needed to rebuild the track by interpolation within `tol`"""
    keep = {0, len(t) - 1}
    stack = [(0, len(t) - 1)]
    while stack:
        a, b = stack.pop()
        if b - a < 2:
            continue
        u = ((t[a + 1:b] - t[a]) / (t[b] - t[a]))[:, None]
        e = err(v[a], v[b], u, v[a + 1:b])
        k = int(e.argmax())
        if e[k] > tol:
            k += a + 1
            keep.add(k)
            stack += [(a, k), (k, b)]
    return sorted(keep)


def lerp_err(a, b, u, v):
    return np.linalg.norm(a * (1 - u) + b * u - v, axis=1)


def slerp_err(a, b, u, v):
    d = float(np.clip(np.dot(a, b), -1, 1))
    if d < 0:                    # the game takes the short way round
        b, d = -b, -d
    th = np.arccos(d)
    q = a * (1 - u) + b * u if th < 1e-4 else (np.sin((1 - u) * th) * a + np.sin(u * th) * b) / np.sin(th)
    q /= np.linalg.norm(q, axis=1, keepdims=True)
    return 2 * np.arccos(np.clip(np.abs((q * v).sum(1)), 0, 1))


def write_mesh(w, name, mesh, skin, materials, surface):
    # rounded, so that points which belong together are equal bit for bit
    pos, nrm = np.round(mesh.pos.reshape(-1, 3), 4), surface.normals(mesh).reshape(-1, 3)
    sink = surface.sink(mesh).reshape(-1, 3)
    uv = mesh.uv.reshape(-1, 2)
    order = np.argsort(-mesh.w.reshape(len(pos), -1), 1)[:, :4]
    if order.shape[1] < 4:
        order = np.pad(order, ((0, 0), (0, 4 - order.shape[1])))
        ww = np.zeros(order.shape)
        ww[:, :mesh.w.shape[-1]] = np.take_along_axis(mesh.w.reshape(len(pos), -1), order[:, :mesh.w.shape[-1]], 1)
    else:
        ww = np.take_along_axis(mesh.w.reshape(len(pos), -1), order, 1)
    ww = ww / ww.sum(1, keepdims=True)
    order = np.where(ww > 0, order, 0)
    prims = []
    for t in np.unique(mesh.tex):
        c = np.repeat(mesh.tex == t, 3)
        rows = np.concatenate([pos[c], nrm[c], uv[c], order[c], ww[c], sink[c]], 1)
        _, first, inv = np.unique(np.round(rows, 4), axis=0, return_index=True, return_inverse=True)
        k = np.where(c)[0][first]
        inv = inv.ravel()
        prims.append({"attributes": {
            "POSITION": w.accessor((vec(pos[k]) * M).astype("f4"), "VEC3", 34962, True),
            "NORMAL": w.accessor(vec(nrm[k]).astype("f4"), "VEC3", 34962),
            "_SINK": w.accessor((vec(sink[k]) * M).astype("f4"), "VEC3", 34962),
            "TEXCOORD_0": w.accessor(uv[k].astype("f4"), "VEC2", 34962),
            "JOINTS_0": w.accessor(order[k].astype("u1"), "VEC4", 34962),
            "WEIGHTS_0": w.accessor(ww[k].astype("f4"), "VEC4", 34962)},
            "indices": w.accessor(inv.astype("u2" if len(k) < 65536 else "u4"), "SCALAR", 34963), "material": materials[int(t)]})
    w.j["meshes"].append({"name": name, "primitives": prims})
    w.j["nodes"].append({"name": name, "mesh": len(w.j["meshes"]) - 1, "skin": skin})
    w.j["scenes"][0]["nodes"].append(len(w.j["nodes"]) - 1)
    return sum(w.j["accessors"][p["attributes"]["POSITION"]]["count"] for p in prims)


def r4(v):
    return [round(float(x), 4) for x in np.ravel(v)]


def export(path, name, rig, groups, textures, clips=(), info=None, whole=None):
    """groups: {bodygroup: [(submodel, Mesh | None)]}; info: game metadata for the scene extras;
    whole: the uncut mesh the submodels come from, see meshops.Surface"""
    surface = mo.Surface(whole)
    w = Writer()
    used = sorted({int(t) for g in groups.values() for _, m in g if m is not None for t in np.unique(m.tex)})
    materials = {}
    for t in used:
        tn, img = textures[t]
        buf = io.BytesIO()
        Image.fromarray(img).save(buf, "PNG", optimize=True)
        w.j["images"].append({"name": tn, "mimeType": "image/png", "bufferView": w.view(buf.getvalue())})
        w.j["textures"].append({"sampler": 0, "source": len(w.j["images"]) - 1})
        mt = {"name": tn, "pbrMetallicRoughness": {"baseColorTexture": {"index": len(w.j["textures"]) - 1}, "metallicFactor": 0,
                                                     "roughnessFactor": .35 if "flesh" in tn else .85}}
        if img.shape[2] == 4:
            mt["alphaMode"], mt["alphaCutoff"] = "MASK", .5
        w.j["materials"].append(mt)
        materials[t] = len(w.j["materials"]) - 1
    J = len(rig.names)
    L = np.array(rig.bind_local())
    for i in range(J):
        n = {"name": rig.names[i], "translation": [float(x) for x in vec(L[i, :3, 3]) * M],
             "rotation": [float(x) for x in quat(rg.to_quat(L[i, :3, :3]))]}
        ch = rig.children(i)
        if ch:
            n["children"] = ch
        w.j["nodes"].append(n)
        if rig.parent[i] < 0:
            w.j["scenes"][0]["nodes"].append(i)
    ibm = np.array([np.linalg.inv(mat(B)).T for B in rig.bind])
    w.j["skins"].append({"joints": list(range(J)), "skeleton": rig.parent.index(-1),
                         "inverseBindMatrices": w.accessor(ibm.reshape(J, 16).astype("f4"), "MAT4")})
    bodygroups, verts = [], 0
    for g, subs in groups.items():
        models = []
        for sn, m in subs:
            if m is None:
                models.append(None)
            else:
                full = f"{g}.{sn}"
                verts += write_mesh(w, full, m, 0, materials, surface)
                models.append(full)
        bodygroups.append({"name": g, "models": models})
    keys = 0
    for c in clips:
        T = np.arange(len(c.local)) / c.fps
        an = {"name": c.name, "channels": [], "samplers": []}
        times = {}
        for i in range(J):
            q = np.array([rg.to_quat(x[i, :3, :3]) for x in c.local])
            for k in range(1, len(q)):
                if np.dot(q[k], q[k - 1]) < 0:
                    q[k] = -q[k]
            p = c.local[:, i, :3, 3]
            for path_, v, err, tol, bind in (("rotation", q, slerp_err, np.radians(.12), rg.to_quat(L[i, :3, :3])),
                                             ("translation", p, lerp_err, .015, L[i, :3, 3])):
                if path_ == "rotation":
                    still = (np.abs(q @ bind) > 1 - 1e-7).all()
                else:
                    still = np.abs(p - bind).max() < .004
                if still:
                    continue
                ks = reduce_keys(T, v, err, tol)
                if len(ks) == 2 and np.abs(v[0] - v[-1]).max() < 1e-5:
                    ks = [0]
                keys += len(ks)
                tk = tuple(ks)
                if tk not in times:
                    times[tk] = w.accessor(T[ks].astype("f4"), "SCALAR", None, True)
                out = quat(v[ks]) if path_ == "rotation" else vec(v[ks]) * M
                an["samplers"].append({"input": times[tk], "output": w.accessor(out.astype("f4"), "VEC4" if path_ == "rotation" else "VEC3"),
                                       "interpolation": "LINEAR"})
                an["channels"].append({"sampler": len(an["samplers"]) - 1, "target": {"node": i, "path": path_}})
        ex = {"duration": round(c.duration, 5), "fps": round(c.fps, 4), "loop": bool(c.loop), "fade_in": c.fade_in, "fade_out": c.fade_out}
        if c.activity:
            ex["activity"], ex["weight"] = c.activity, c.weight
        if c.speed:
            ex["speed"] = round(c.speed, 3)
        if c.additive:
            ex["additive"] = True
        if c.events:
            ex["events"] = [{"time": round(t, 4), "event": e, **({"options": o} if o else {})} for t, e, o in c.events]
        ex.update(c.extra)
        an["extras"] = ex
        w.j["animations"].append(an)
    w.j["scenes"][0]["name"] = name
    w.j["scenes"][0]["extras"] = {"hunger_model": {"version": 1, "bodygroups": bodygroups, **(info or {})}}
    w.save(path)
    import os
    print(f"  {os.path.basename(path)}: {os.path.getsize(path) / 1024:.0f} KB, {J} joints, {verts} verts, {len(clips)} clips, {keys} keys")
