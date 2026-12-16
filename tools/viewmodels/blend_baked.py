"""Blender scene for fitting our arms mesh onto a weapon's own skeleton (baked arms).

    blender -b -P tools/viewmodels/blend_baked.py -- <roster.json> <v_weapon.mdl> <out.blend>

The scene holds the weapon's skeleton (the pack's bones, no arms_* bones) with
every sequence on the timeline, the weapon mesh, the pack's own arms (see-through
reference) and "arms": our arms mesh skinned directly to the pack's bones with
ordinary vertex groups, one bone per vertex (GoldSrc has no blending).

Fit it like any skinned mesh: in Edit Mode at the rest pose, move vertices so
our arms cover the pack arms; reassign vertex groups where needed. Anything that
matches at rest matches in every frame.

The text block "export_arms" (Alt+P) writes the mesh to align/<weapon>_arms.json
and sets "baked_arms" on the roster entry; build.py then compiles the mesh into
the weapon and drops the arms_* bones (the shared v_arms.mdl is not drawn on it).
Regenerating the scene reloads the mesh from that json, so edits are kept.
"""

import json
import math
import os
import sys

import bpy
import numpy as np
from mathutils import Matrix

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import goldsrc_mdl as g  # noqa: E402

argv = sys.argv[sys.argv.index("--") + 1:]
ROSTER, NAME, OUT = os.path.abspath(argv[0]), argv[1], os.path.abspath(argv[2])
root = os.path.dirname(ROSTER)
cfg = json.load(open(ROSTER, encoding="utf-8"))
entry = next(w for w in cfg["weapons"] if w["output"] == NAME)
rel = lambda p: os.path.normpath(os.path.join(root, p))
stem = os.path.splitext(NAME)[0]
# the converted model with arms_* bones (build.py keeps it in build/<name>/ even when baking)
weapon = g.read_mdl(os.path.join(root, "build", stem, NAME))
arms = g.read_mdl(os.path.join(rel(cfg["output"]), cfg["arms"]))
source = g.read_mdl(rel(entry["source"]))
JSON_PATH = os.path.join(root, "align", stem + "_arms.json")

nb = next(i for i, b in enumerate(weapon.bones) if b.name.startswith("arms_"))
bones = weapon.bones[:nb]
wnames = [b.name for b in weapon.bones]
bind_full = weapon.world_transforms(weapon.bind_pose())
rest_world = bind_full[:nb]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = 30


def M(a):
    return Matrix([list(r) for r in a])


# --- armature: the pack's bones ---------------------------------------------------
arm_data = bpy.data.armatures.new("weapon")
arm_obj = bpy.data.objects.new("weapon", arm_data)
scene.collection.objects.link(arm_obj)
arm_data.display_type = "STICK"
arm_obj.show_in_front = True
bpy.context.view_layer.objects.active = arm_obj
bpy.ops.object.mode_set(mode="EDIT")
for i, b in enumerate(bones):
    eb = arm_data.edit_bones.new(b.name)
    eb.head, eb.tail = (0, 0, 0), (0, 1.0, 0)
    eb.matrix = M(rest_world[i])
for b in bones:
    if b.parent >= 0:
        arm_data.edit_bones[b.name].parent = arm_data.edit_bones[bones[b.parent].name]
bpy.ops.object.mode_set(mode="OBJECT")

# --- animation ------------------------------------------------------------------------
rest_rel = [rest_world[i] if b.parent < 0 else np.linalg.inv(rest_world[b.parent]) @ rest_world[i]
            for i, b in enumerate(bones)]
action = bpy.data.actions.new("sequences")
arm_obj.animation_data_create()
arm_obj.animation_data.action = action
samples = {i: {"loc": [[], [], []], "rot": [[], [], [], []]} for i in range(nb)}
times = []
start = 1
for seq in weapon.sequences:
    scene.timeline_markers.new(f"{seq.name} ({seq.numframes} fr)", frame=start)
    for f, pose in enumerate(seq.frames[0]):
        times.append(start + f)
        for i in range(nb):
            basis = M(np.linalg.inv(rest_rel[i]) @ g.make_transform(pose[i][:3], pose[i][3:]))
            loc, q, _ = basis.decompose()
            for k in range(3):
                samples[i]["loc"][k].append(loc[k])
            for k in range(4):
                samples[i]["rot"][k].append(q[k])
    start += seq.numframes + 10
scene.frame_start, scene.frame_end = 1, start - 10
for pb in arm_obj.pose.bones:
    pb.rotation_mode = "QUATERNION"


def put_curve(path, index, group, values):
    try:
        fc = action.fcurves.new(path, index=index, action_group=group)
    except (AttributeError, TypeError):
        fc = action.fcurve_ensure_for_datablock(arm_obj, path, index=index, group_name=group)
    fc.keyframe_points.add(len(values))
    fc.keyframe_points.foreach_set("co", [c for t, v in zip(times, values) for c in (t, v)])
    for kp in fc.keyframe_points:
        kp.interpolation = "LINEAR"
    fc.update()


for i in range(nb):
    name = bones[i].name
    q = np.array(samples[i]["rot"]).T
    for k in range(1, len(q)):
        if q[k] @ q[k - 1] < 0:
            q[k] = -q[k]
    for k in range(3):
        put_curve(f'pose.bones["{name}"].location', k, name, samples[i]["loc"][k])
    for k in range(4):
        put_curve(f'pose.bones["{name}"].rotation_quaternion', k, name, list(q[:, k]))


# --- materials --------------------------------------------------------------------------
_mats = {}


def material(tex, alpha=1.0):
    key = (tex.name, alpha)
    if key in _mats:
        return _mats[key]
    pal = np.frombuffer(tex.palette, dtype=np.uint8).reshape(256, 3)
    idx = np.frombuffer(tex.pixels, dtype=np.uint8).reshape(tex.height, tex.width)
    rgba = np.dstack([pal[idx], np.full(idx.shape, 255, np.uint8)]).astype(np.float32) / 255.0
    img = bpy.data.images.get(tex.name)
    if img is None:
        img = bpy.data.images.new(tex.name, tex.width, tex.height, alpha=True)
        img.pixels = rgba[::-1].ravel()
        img.pack()
    mat = bpy.data.materials.new(tex.name + ("_ref" if alpha < 1 else ""))
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    tn = nt.nodes.new("ShaderNodeTexImage")
    tn.image = img
    tn.interpolation = "Closest"
    nt.links.new(tn.outputs["Color"], bsdf.inputs["Base Color"])
    if alpha < 1:
        bsdf.inputs["Alpha"].default_value = alpha
        if hasattr(mat, "surface_render_method"):
            mat.surface_render_method = "BLENDED"
        else:
            mat.blend_method = "BLEND"
    mat.diffuse_color = (1, 1, 1, alpha)
    mat["gs_texture"] = tex.name
    _mats[key] = mat
    return mat


def make_mesh(name, tris, alpha=1.0):
    """tris: list of (texture, [(pos, normal, (u, v), bone name) x3]) in rest space."""
    verts, faces, uvs, groups, mats, mat_list = [], [], [], [], [], []
    for tex, corners in tris:
        mat = material(tex, alpha)
        if mat not in mat_list:
            mat_list.append(mat)
        base = len(verts)
        for p, _n, uv, bn in corners:
            verts.append(tuple(p))
            uvs.append(uv)
            groups.append(bn)
        faces.append((base, base + 1, base + 2))
        mats.append(mat_list.index(mat))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    uvl = me.uv_layers.new()
    for poly in me.polygons:
        poly.material_index = mats[poly.index]
        for li in poly.loop_indices:
            uvl.data[li].uv = uvs[me.loops[li].vertex_index]
    for m in mat_list:
        me.materials.append(m)
    obj = bpy.data.objects.new(name, me)
    scene.collection.objects.link(obj)
    for vi, n in enumerate(groups):
        (obj.vertex_groups.get(n) or obj.vertex_groups.new(name=n)).add([vi], 1.0, "REPLACE")
    obj.parent = arm_obj
    obj.modifiers.new("armature", "ARMATURE").object = arm_obj
    return obj


def model_tris(model, world, bone_name, keep, scale=1.0):
    out = []
    for bp in model.bodyparts:
        if not bp.models:
            continue
        for me in bp.models[0].meshes:
            tex = model.textures[model.skinfamilies[0][me.skinref]]
            if not keep(tex):
                continue
            for tri in me.triangles:
                corners = []
                for v in tri:
                    bn = bone_name(v.bone)
                    if bn is None:
                        break
                    w = world(v.bone)
                    corners.append((w[:3, :3] @ (np.array(v.pos) * scale) + w[:3, 3], None,
                                    (v.s / tex.width, 1.0 - v.t / tex.height), bn))
                else:
                    out.append((tex, corners))
    return out


# the weapon itself (drop anchor triangles on arms bones)
make_mesh("weapon_mesh", model_tris(weapon, lambda b: bind_full[b],
                                    lambda b: wnames[b] if b < nb else None, lambda t: True))

# the pack's own arms as the reference
widx = {n: i for i, n in enumerate(wnames)}
words = ("hand", "glove", "finger", "view_skin", "sleeve", "thumb", "arm")
pack = make_mesh("pack_arms", model_tris(
    source, lambda b: bind_full[widx[source.bones[b].name]] if source.bones[b].name in widx else np.eye(4),
    lambda b: source.bones[b].name if source.bones[b].name in widx and widx[source.bones[b].name] < nb else None,
    lambda t: any(w in t.name.lower() for w in words), scale=0.915), alpha=0.35)
pack.show_wire = True
pack.hide_render = True

# --- our arms -----------------------------------------------------------------------------
tex_by_name = {t.name: t for t in arms.textures}
if os.path.exists(JSON_PATH):
    data = json.load(open(JSON_PATH, encoding="utf-8"))
    tris = [(tex_by_name[t["texture"]], [(c[0:3], c[3:6], (c[6], c[7]), c[8]) for c in t["corners"]])
            for t in data["triangles"]]
    print(f"loaded {len(tris)} triangles from {JSON_PATH}")
else:
    # first time: each arms_* bone goes to the pack bone that its pack-arm neighbourhood is
    # skinned to (a vote of the nearest pack-arm vertices in the first idle frame); the mesh is
    # placed as it shows in that frame, moved to the rest pose
    f0 = weapon.world_transforms(weapon.sequences[0].frames[0][0])
    sidx = {b.name: i for i, b in enumerate(source.bones)}
    pk_pos, pk_bone = [], []
    for bp in source.bodyparts:
        for me in (bp.models[0].meshes if bp.models else []):
            tex = source.textures[source.skinfamilies[0][me.skinref]]
            if not any(w in tex.name.lower() for w in words):
                continue
            for tri in me.triangles:
                for v in tri:
                    n = source.bones[v.bone].name
                    if n in widx and widx[n] < nb:
                        w = f0[widx[n]]
                        pk_pos.append(w[:3, :3] @ (np.array(v.pos) * 0.915) + w[:3, 3])
                        pk_bone.append(widx[n])
    pk_pos, pk_bone = np.array(pk_pos), np.array(pk_bone)
    votes = {}
    for bp in arms.bodyparts:
        for me in (bp.models[0].meshes if bp.models else []):
            for tri in me.triangles:
                for v in tri:
                    n = arms.bones[v.bone].name
                    if n not in widx:
                        continue
                    a = widx[n]
                    w = f0[a]
                    p = w[:3, :3] @ np.array(v.pos) + w[:3, 3]
                    near = np.argsort(np.linalg.norm(pk_pos - p, axis=1))[:6]
                    for k in near:
                        votes.setdefault(a, {}).setdefault(int(pk_bone[k]), 0)
                        votes[a][int(pk_bone[k])] += 1
    carrier = {}
    for a in range(nb, len(weapon.bones)):
        if a in votes:
            carrier[a] = max(votes[a], key=votes[a].get)
        else:  # no mesh on it: follow its parent's choice
            carrier[a] = carrier.get(weapon.bones[a].parent, weapon.bones[a].parent)
        print(f"  {wnames[a]:22s} -> {wnames[carrier[a]]}")
    move = {a: bind_full[p] @ np.linalg.inv(f0[p]) @ f0[a] for a, p in carrier.items()}
    tris = model_tris(arms, lambda b: move[widx[arms.bones[b].name]] if arms.bones[b].name in widx else np.eye(4),
                      lambda b: wnames[carrier[widx[arms.bones[b].name]]] if arms.bones[b].name in widx else None,
                      lambda t: True)
make_mesh("arms", tris)

# --- camera and lights -------------------------------------------------------------------
cam = bpy.data.objects.new("eye", bpy.data.cameras.new("eye"))
scene.collection.objects.link(cam)
scene.camera = cam
cam.data.sensor_fit = "VERTICAL"
cam.data.angle = math.radians(73.74)
cam.data.clip_start = 1.0
cam.rotation_euler = (math.pi / 2, 0, -math.pi / 2)
scene.render.resolution_x, scene.render.resolution_y = 3440, 1440
for name, loc, e in (("key", (-10, -30, 40), 20000), ("fill", (-10, 40, 10), 7000)):
    ld = bpy.data.lights.new(name, "POINT")
    ld.energy = e
    lo = bpy.data.objects.new(name, ld)
    lo.location = loc
    scene.collection.objects.link(lo)

# --- export script ----------------------------------------------------------------------------
arm_obj["roster"] = ROSTER
arm_obj["weapon"] = NAME
arm_obj["json"] = JSON_PATH
EXPORT = '''"""Write the "arms" mesh (its rest shape, as Edit Mode shows it) for the build.

Alt+P here. Then rebuild:  tools\\\\viewmodels\\\\Update-Weapon.ps1 <weapon>
Each vertex goes to its strongest vertex group (GoldSrc: one bone per vertex).
"""
import json, os
import bpy

arm = bpy.data.objects["weapon"]
obj = bpy.data.objects["arms"]
me = obj.data
me.calc_loop_triangles()
gname = {vg.index: vg.name for vg in obj.vertex_groups}
bones = set(arm.data.bones.keys())
missing = 0
def bone_of(v):
    global missing
    ws = [(e.weight, gname[e.group]) for e in v.groups if gname[e.group] in bones and e.weight > 0]
    if not ws:
        missing += 1
        return None
    return max(ws)[1]
uv = me.uv_layers.active.data
out = []
for lt in me.loop_triangles:
    mat = me.materials[lt.material_index]
    corners = []
    for li, vi in zip(lt.loops, lt.vertices):
        v = me.vertices[vi]
        b = bone_of(v)
        if b is None:
            break
        n = me.corner_normals[li].vector if hasattr(me, "corner_normals") else v.normal
        corners.append([*v.co, *n, *uv[li].uv, b])
    else:
        out.append({"texture": mat.get("gs_texture", mat.name), "corners": corners})
path = arm["json"]
json.dump({"triangles": out}, open(path, "w", encoding="utf-8"))
cfg = json.load(open(arm["roster"], encoding="utf-8"))
entry = next(w for w in cfg["weapons"] if w["output"] == arm["weapon"])
entry["baked_arms"] = os.path.relpath(path, os.path.dirname(arm["roster"])).replace(os.sep, "/")
json.dump(cfg, open(arm["roster"], "w", encoding="utf-8"), indent=2)
print(f"exported {len(out)} triangles to {path}" + (f"; {missing} vertices without a bone group were skipped" if missing else ""))
'''
bpy.data.texts.new("export_arms").from_string(EXPORT)
bpy.data.texts.new("README").from_string(__doc__)

scene.frame_set(1)
bpy.ops.wm.save_as_mainfile(filepath=OUT)
print(f"wrote {OUT}: {nb} bones, {len(weapon.sequences)} sequences")
