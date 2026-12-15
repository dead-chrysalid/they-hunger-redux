"""Inventory models: world models cut from view models, and render meshes.

    python tools/inventory/extract_models.py <models.json> [--only name ...] [--no-compile]

models.json (paths relative to its own folder):
{
  "studiomdl": "D:/Modding/theyhunger/studiomdl.exe",
  "content": "../../..",                       // content repo root
  "world_output": "HungerRedux/models/weapons/world",   // relative to content
  "render_output": "build/render",             // OBJ + PNG for tools/inventory/render_items.py
  "models": [
    { "name": "w_colt1902", "source": "HungerRedux/models/weapons/view/v_colt1902.mdl",
      "root": "joint41", "exclude": ["arms_*"], "length": 12.0, "compile": true },
    { "name": "w_9mm_mag", "source": ".../v_colt1902.mdl", "root": "joint41", "bones": ["joint44"], ... },
    { "name": "i_adrenaline", "source": ".../w_adrenaline.mdl", "compile": false }    // render only
  ]
}

Geometry is posed at frame 0 of the first sequence (or "sequence"/"frame"),
expressed in the "root" bone's frame and laid flat: the longest extent runs
along +Y, the thinnest along +Z (up), so a world model lies on its side on
the floor with its base at z = 0. "length" rescales the longest extent (units).
"copies": [[dx, dy, dz], ...] adds instances at offsets (after laying flat).
"close_side": true rebuilds a missing flat side (view models often skip the face
the camera never sees): faces lying across the thin axis (Z) are mirrored to
the opposite side when only one side has them.
"mirror_side": 0.35 mirrors every face of the fuller side whose normal leans
along Z by more than that, for curved parts with holes on one side.
"mirror_bones": {"bones": [...], "threshold": t} does that for those bones only.
"cap_ends": [u0, v0, u1, v1] closes both ends of the long axis with a quad.
"flip": ["x", "y"] turns the result 180 degrees about Z (x and y) or flips
it over (z: rotate 180 about Y) when the automatic frame faces the wrong way.
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "viewmodels"))

import goldsrc_mdl as g  # noqa: E402

try:
    from PIL import Image
except ImportError:  # render export needs Pillow
    Image = None


def bone_selected(model, bone, spec) -> bool:
    name = model.bones[bone].name
    include = spec.get("bones")
    if include and not any(fnmatch.fnmatch(name, p) for p in include):
        return False
    return not any(fnmatch.fnmatch(name, p) for p in spec.get("exclude", ["arms_*"]))


def posed_triangles(model, spec):
    """-> list of (texture index, [(pos, normal, (u, v)) x3]) in root-bone space."""
    seq = model.sequences[spec.get("sequence", 0)] if model.sequences else None
    pose = seq.frames[0][min(spec.get("frame", 0), seq.numframes - 1)] if seq else model.bind_pose()
    world = model.world_transforms(pose)
    root = model.bone_index(spec["root"]) if spec.get("root") else 0
    inv = np.linalg.inv(world[max(root, 0)])
    body = spec.get("body", {})
    out = []
    for bp in model.bodyparts:
        sub = bp.models[body.get(bp.name, 0)] if bp.models else None
        if sub is None:
            continue
        for mesh in sub.meshes:
            tex_index = model.skinfamilies[0][mesh.skinref] if model.skinfamilies else mesh.skinref
            if tex_index in spec.get("skip_textures_index", []) or \
                    any(fnmatch.fnmatch(model.textures[tex_index].name, p) for p in spec.get("skip_textures", [])):
                continue
            tex = model.textures[tex_index]
            for tri in mesh.triangles:
                if not all(bone_selected(model, v.bone, spec) for v in tri):
                    continue
                verts = []
                for v in tri:
                    m = inv @ world[v.bone]
                    p = m[:3, :3] @ np.array(v.pos) + m[:3, 3]
                    n = (inv @ world[v.normal_bone])[:3, :3] @ np.array(v.normal)
                    n = n / (np.linalg.norm(n) or 1.0)
                    verts.append((p, n, (v.s / tex.width, 1.0 - v.t / tex.height)))
                out.append((tex_index, verts))
    return out


def lay_flat(tris, spec):
    """Rotate into the floor frame (long axis Y, thin axis Z), scale, base at z = 0."""
    pts = np.array([v[0] for _, vs in tris for v in vs])
    ext = pts.max(0) - pts.min(0)
    order = np.argsort(ext)  # thin, mid, long
    R = np.zeros((3, 3))
    R[2, order[0]] = 1.0  # thin -> Z
    R[0, order[1]] = 1.0  # mid  -> X
    R[1, order[2]] = 1.0  # long -> Y
    if np.linalg.det(R) < 0:
        R[0] = -R[0]
    for f in spec.get("flip", []):
        if f in ("x", "y"):
            R = np.diag([-1.0, -1.0, 1.0]) @ R
        elif f == "z":
            R = np.diag([-1.0, 1.0, -1.0]) @ R
    if "rotate" in spec:  # extra degrees about X, Y, Z (applied in that order)
        rx, ry, rz = np.radians(spec["rotate"])
        R = g.euler_to_matrix((rx, ry, rz)) @ R
    pts = pts @ R.T
    scale = spec["length"] / (pts.max(0) - pts.min(0))[1] if spec.get("length") else 1.0
    center = (pts.max(0) + pts.min(0)) / 2.0
    offset = np.array([-center[0], -center[1], -pts.min(0)[2]]) * scale
    res = []
    for ti, vs in tris:
        res.append((ti, [((R @ p) * scale + offset, R @ n, uv) for p, n, uv in vs]))
    return res


def close_side(tris, threshold=0.7, force=False):
    """Mirror the one existing side (faces whose normal leans along Z by more
    than threshold) onto the other side, where the view model left holes."""
    pts = np.array([v[0] for _, vs in tris for v in vs])
    zmin, zmax = pts.min(0)[2], pts.max(0)[2]
    def face_n(vs):
        a, b, c = (np.array(v[0]) for v in vs)
        n = np.cross(b - a, c - a)
        return n / (np.linalg.norm(n) or 1.0)
    up = [t for t in tris if face_n(t[1])[2] > threshold]
    down = [t for t in tris if face_n(t[1])[2] < -threshold]
    area = lambda ts: sum(np.linalg.norm(np.cross(np.array(vs[1][0]) - np.array(vs[0][0]),
                                                   np.array(vs[2][0]) - np.array(vs[0][0]))) for _, vs in ts)
    src = up if area(up) > area(down) else down
    if not force and min(area(up), area(down)) > 0.5 * max(area(up), area(down)):
        return tris  # both sides are there
    mirrored = []
    for ti, vs in src:
        out = [(np.array([p[0], p[1], zmin + zmax - p[2]]), np.array([n[0], n[1], -n[2]]), uv) for p, n, uv in vs]
        mirrored.append((ti, out[::-1]))  # mirrored winding
    return tris + mirrored


def cap_ends(tris, uv_rect, tex_index=None):
    """Close the open ends of a box-like part: one quad at each end of the long
    axis (Y), spanning the X/Z extent, textured from uv_rect [u0, v0, u1, v1]."""
    pts = np.array([v[0] for _, vs in tris for v in vs])
    lo, hi = pts.min(0), pts.max(0)
    ti = tris[0][0] if tex_index is None else tex_index
    u0, v0, u1, v1 = uv_rect
    out = list(tris)
    for y, sign in ((lo[1], -1.0), (hi[1], 1.0)):
        n = np.array([0.0, sign, 0.0])
        a = (np.array([lo[0], y, lo[2]]), n, (u0, v0))
        b = (np.array([hi[0], y, lo[2]]), n, (u1, v0))
        c = (np.array([hi[0], y, hi[2]]), n, (u1, v1))
        d = (np.array([lo[0], y, hi[2]]), n, (u0, v1))
        quad = [(ti, [a, b, c]), (ti, [a, c, d])]
        if sign < 0:
            quad = [(t, vs[::-1]) for t, vs in quad]
        out += quad
    return out


def texture_rgba(tex):
    pal = np.frombuffer(tex.palette, dtype=np.uint8).reshape(256, 3)
    idx = np.frombuffer(tex.pixels, dtype=np.uint8).reshape(tex.height, tex.width)
    rgb = pal[idx]
    alpha = np.full(idx.shape, 255, np.uint8)
    if tex.flags & 0x40:  # masked: palette index 255 is transparent
        alpha[idx == 255] = 0
    return np.dstack([rgb, alpha])


def write_render_mesh(path_base, model, tris):
    """OBJ + MTL + PNG textures for Blender."""
    folder = os.path.dirname(path_base)
    name = os.path.basename(path_base)
    os.makedirs(folder, exist_ok=True)
    used = sorted({ti for ti, _ in tris})
    with open(path_base + ".mtl", "w", newline="\n") as f:
        for ti in used:
            tex = model.textures[ti]
            png = f"{name}_{os.path.splitext(tex.name)[0]}.png"
            Image.fromarray(texture_rgba(tex), "RGBA").save(os.path.join(folder, png))
            flags = []
            if tex.flags & 0x02: flags.append("flatshade")
            if tex.flags & 0x04: flags.append("chrome")
            if tex.flags & 0x08: flags.append("fullbright")
            if tex.flags & 0x20: flags.append("additive")
            if tex.flags & 0x40: flags.append("masked")
            f.write(f"newmtl tex{ti}\n# flags {' '.join(flags)}\nmap_Kd {png}\n\n")
    with open(path_base + ".obj", "w", newline="\n") as f:
        f.write(f"mtllib {name}.mtl\n")
        vi = 1
        for ti in used:
            f.write(f"usemtl tex{ti}\n")
            for t, vs in tris:
                if t != ti:
                    continue
                for p, n, uv in vs:
                    f.write(f"v {p[0]:.5f} {p[1]:.5f} {p[2]:.5f}\n")
                    f.write(f"vn {n[0]:.5f} {n[1]:.5f} {n[2]:.5f}\n")
                    f.write(f"vt {uv[0]:.5f} {uv[1]:.5f}\n")
                f.write(f"f {vi}/{vi}/{vi} {vi + 1}/{vi + 1}/{vi + 1} {vi + 2}/{vi + 2}/{vi + 2}\n")
                vi += 3


def compile_world_model(work, out_path, model, tris, studiomdl):
    os.makedirs(work, exist_ok=True)
    used = sorted({ti for ti, _ in tris})
    names = {}
    for ti in used:
        tex = model.textures[ti]
        fname = g.texture_file_name(tex)
        g.write_bmp(os.path.join(work, fname), tex)
        names[ti] = fname
    bone = g.Bone("root", -1, 0, [-1] * 6, [0, 0, 0, 0, 0, 0], [1] * 6)
    # studiomdl caps unique vertex positions per body part (2048): pack the
    # triangles, texture by texture, into as many body parts as needed.
    chunks, current, seen = [], [], set()
    for ti in used:
        for t, vs in tris:
            if t != ti:
                continue
            keys = {tuple(np.round(p, 4)) for p, _, _ in vs}
            if current and len(seen | keys) > 1900:
                chunks.append(current)
                current, seen = [], set()
            current.append((t, vs))
            seen |= keys
    if current:
        chunks.append(current)
    for ci, chunk in enumerate(chunks):
        with open(os.path.join(work, f"ref{ci}.smd"), "w", newline="\n") as f:
            g.write_skeleton(f, [bone], [[(0, 0, 0, 0, 0, 0)]])
            f.write("triangles\n")
            for ti, vs in chunk:
                f.write(names[ti] + "\n")
                for p, n, uv in vs:
                    f.write("0 " + " ".join(g._fmt(x) for x in (*p, *n)) + f" {g._fmt(uv[0])} {g._fmt(uv[1])}\n")
            f.write("end\n")
    g.write_animation_smd(os.path.join(work, "idle.smd"), [bone], [[(0, 0, 0, 0, 0, 0)]])
    modelname = os.path.basename(out_path)
    qc = [f'$modelname "{modelname}"', '$cd "."', '$cdtexture "."', "$scale 1.0"]
    qc += [f'$body "body{ci}" "ref{ci}"' for ci in range(len(chunks))]
    for ti in used:
        tex = model.textures[ti]
        for bit, mode in g.TEX_FLAGS.items():
            if tex.flags & bit:
                qc.append(f'$texrendermode "{names[ti]}" "{mode}"')
    qc.append('$sequence "idle" "idle" fps 1 loop')
    open(os.path.join(work, "model.qc"), "w", newline="\n").write("\n".join(qc) + "\n")
    r = subprocess.run([studiomdl, "model.qc"], cwd=work, capture_output=True, text=True)
    built = os.path.join(work, modelname)
    if r.returncode != 0 or not os.path.exists(built):
        raise RuntimeError(f"studiomdl failed for {modelname}:\n{r.stdout[-2000:]}\n{r.stderr[-2000:]}")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    os.replace(built, out_path)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("config")
    ap.add_argument("--only", nargs="*", default=[])
    ap.add_argument("--no-compile", action="store_true")
    args = ap.parse_args()

    root = os.path.dirname(os.path.abspath(args.config))
    cfg = json.load(open(args.config, encoding="utf-8"))
    rel = lambda p: os.path.normpath(os.path.join(root, p))
    content = rel(cfg["content"])
    render_dir = rel(cfg["render_output"])
    for spec in cfg["models"]:
        if args.only and spec["name"] not in args.only:
            continue
        model = g.read_mdl(os.path.join(content, spec["source"]))
        raw = posed_triangles(model, spec)
        part = []
        if spec.get("mirror_bones"):  # {"bones": [...], "threshold": t}: close only these bones' open side
            mb = spec["mirror_bones"]
            part = posed_triangles(model, dict(spec, bones=mb["bones"]))
        tris = lay_flat(raw + part, spec)
        if part:
            tris, part = tris[:len(raw)], tris[len(raw):]
            mirrored = close_side(part, float(mb.get("threshold", 0.7)), force=True)[len(part):]
            tris = tris + mirrored
        if spec.get("close_side"):
            tris = close_side(tris)
        if spec.get("mirror_side"):  # threshold: also curved sides (guns)
            tris = close_side(tris, float(spec["mirror_side"]), force=True)
        if spec.get("cap_ends"):
            tris = cap_ends(tris, spec["cap_ends"])
        if spec.get("copies"):  # extra instances at offsets, e.g. a handful of shells
            base = list(tris)
            for off in spec["copies"]:
                o = np.array(off, dtype=float)
                tris += [(ti, [(p + o, n, uv) for p, n, uv in vs]) for ti, vs in base]
        if not tris:
            print(f"{spec['name']}: no triangles selected")
            continue
        pts = np.array([v[0] for _, vs in tris for v in vs])
        write_render_mesh(os.path.join(render_dir, spec["name"]), model, tris)
        line = f"{spec['name']}: {len(tris)} tris, size {np.round(pts.max(0) - pts.min(0), 1)}"
        if spec.get("compile", True) and not args.no_compile:
            out = os.path.join(content, spec.get("output", cfg["world_output"]), spec["name"] + ".mdl")
            compile_world_model(os.path.join(root, "build", spec["name"]), out, model, tris, cfg["studiomdl"])
            line += f" -> {os.path.relpath(out, content)}"
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
