"""Blender scene for aligning the first-person arms on a weapon by hand.

    blender -b -P tools/viewmodels/blend_arms.py -- <roster.json> <v_weapon.mdl> <out.blend>

Builds, from the roster's converted weapon (build/<name>/<name>.mdl), the arms
model and the weapon's source model:

  * "weapon" armature: every bone of the converted view model, with all its
    sequences one after another on the timeline (a marker at each start);
  * "weapon_mesh": the weapon itself;
  * "arms": our arms (v_arms.mdl) skinned to the arms_* bones;
  * "pack_arms": the source model's own arms, see-through, as the reference;
  * "eye" camera: the game's view (vertical FOV 73.74, 21:9).

The arms_* bones are not keyed: a change made to one in pose mode moves it
under its parent bone the same way in every frame. arms_*_elbow (the upper-arm
sleeve) and arms_*_bend follow our forearm and the pack's upper arm by
constraint, as the build places them; move the hands and forearms.

The text block "save_arm_offsets" writes the current arms_* pose into the
roster ("arm_overrides" on this weapon); build.py then bakes it into the model.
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
weapon = g.read_mdl(os.path.join(root, "build", os.path.splitext(NAME)[0], NAME))
arms = g.read_mdl(os.path.join(rel(cfg["output"]), cfg["arms"]))
source = g.read_mdl(rel(entry["source"]))

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = 30


def M(a):
    return Matrix([list(r) for r in a])


# --- armature -------------------------------------------------------------------
rest_world = weapon.world_transforms(weapon.bind_pose())
arm_data = bpy.data.armatures.new("weapon")
arm_obj = bpy.data.objects.new("weapon", arm_data)
scene.collection.objects.link(arm_obj)
arm_data.display_type = "STICK"
arm_obj.show_in_front = True
bpy.context.view_layer.objects.active = arm_obj
bpy.ops.object.mode_set(mode="EDIT")
for i, b in enumerate(weapon.bones):
    eb = arm_data.edit_bones.new(b.name)
    eb.head = (0, 0, 0)
    eb.tail = (0, 0.6 if b.name.startswith("arms_") and any(f in b.name for f in ("thumb", "index", "middle", "ring", "pinky")) else 1.5, 0)
    eb.matrix = M(rest_world[i])
for i, b in enumerate(weapon.bones):
    if b.parent >= 0:
        arm_data.edit_bones[b.name].parent = arm_data.edit_bones[weapon.bones[b.parent].name]
# the elbow follows our forearm (as the build places it): a helper on the forearm marks the spot
for side in "LR":
    e, f = arm_data.edit_bones.get(f"arms_{side}_elbow"), arm_data.edit_bones.get(f"arms_{side}_forearm")
    if e is None or f is None or not e.parent or e.parent.name == f.name:
        continue
    h = arm_data.edit_bones.new(f"helper_{side}_elbow")
    h.head, h.tail = (0, 0, 0), (0, 1, 0)
    h.matrix = e.matrix.copy()
    h.parent = f
bpy.ops.object.mode_set(mode="OBJECT")

# bone colours: our arms in one collection, the rest hidden by default
coll_arms = arm_data.collections.new("our arms (move these)")
coll_rest = arm_data.collections.new("weapon and pack rig")
for b in arm_data.bones:
    movable = b.name.startswith("arms_") and not b.name.endswith("_bend")
    (coll_arms if movable else coll_rest).assign(b)
coll_rest.is_visible = False

# --- animation: all sequences on one timeline --------------------------------------
rest_rel = []
for i, b in enumerate(weapon.bones):
    W = rest_world[i]
    rest_rel.append(W if b.parent < 0 else np.linalg.inv(rest_world[b.parent]) @ W)

action = bpy.data.actions.new("sequences")
arm_obj.animation_data_create()
arm_obj.animation_data.action = action
keyed = [i for i, b in enumerate(weapon.bones) if not b.name.startswith("arms_")]
start = 1
samples = {i: {"loc": [[], [], []], "rot": [[], [], [], []]} for i in keyed}
times = []
for seq in weapon.sequences:
    scene.timeline_markers.new(f"{seq.name} ({seq.numframes} fr)", frame=start)
    for f, pose in enumerate(seq.frames[0]):
        times.append(start + f)
        for i in keyed:
            L = g.make_transform(pose[i][:3], pose[i][3:])
            basis = M(np.linalg.inv(rest_rel[i]) @ L)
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
    """One fcurve with a key per sample (layered actions in Blender 4.4+ need a slot)."""
    try:
        fc = action.fcurves.new(path, index=index, action_group=group)
    except (AttributeError, TypeError):
        fc = action.fcurve_ensure_for_datablock(arm_obj, path, index=index, group_name=group)
    fc.keyframe_points.add(len(values))
    co = [c for t, v in zip(times, values) for c in (t, v)]
    fc.keyframe_points.foreach_set("co", co)
    for kp in fc.keyframe_points:
        kp.interpolation = "LINEAR"
    fc.update()


for i in keyed:
    name = weapon.bones[i].name
    # quaternion sign continuity
    q = np.array(samples[i]["rot"]).T
    for k in range(1, len(q)):
        if q[k] @ q[k - 1] < 0:
            q[k] = -q[k]
    for k in range(3):
        put_curve(f'pose.bones["{name}"].location', k, name, samples[i]["loc"][k])
    for k in range(4):
        put_curve(f'pose.bones["{name}"].rotation_quaternion', k, name, list(q[:, k]))

# the elbow: at the end of our forearm, aimed at the pack's shoulder
for side in "LR":
    pb = arm_obj.pose.bones.get(f"arms_{side}_elbow")
    if pb is None or f"helper_{side}_elbow" not in arm_obj.pose.bones:
        continue
    c = pb.constraints.new("COPY_TRANSFORMS")
    c.target, c.subtarget = arm_obj, f"helper_{side}_elbow"
    c = pb.constraints.new("DAMPED_TRACK")
    c.target, c.subtarget = arm_obj, arm_obj.pose.bones[f"arms_{side}_elbow"].bone.parent.name
    c.track_axis = "TRACK_NEGATIVE_Z"

# the elbow joint bone: halfway between the forearm and the upper arm
for side in "LR":
    pb = arm_obj.pose.bones.get(f"arms_{side}_bend")
    if pb is None:
        continue
    c1 = pb.constraints.new("COPY_TRANSFORMS")
    c1.target, c1.subtarget = arm_obj, f"arms_{side}_elbow"
    c2 = pb.constraints.new("COPY_ROTATION")
    c2.target, c2.subtarget = arm_obj, f"arms_{side}_forearm"
    c2.influence = 0.5


# --- meshes ---------------------------------------------------------------------------

def material(model, ti, cache, alpha=1.0, tint=None):
    key = (id(model), ti, alpha)
    if key in cache:
        return cache[key]
    tex = model.textures[ti]
    pal = np.frombuffer(tex.palette, dtype=np.uint8).reshape(256, 3)
    idx = np.frombuffer(tex.pixels, dtype=np.uint8).reshape(tex.height, tex.width)
    rgba = np.dstack([pal[idx], np.full(idx.shape, 255, np.uint8)]).astype(np.float32) / 255.0
    img = bpy.data.images.new(os.path.splitext(tex.name)[0], tex.width, tex.height, alpha=True)
    img.pixels = rgba[::-1].ravel()
    img.pack()
    mat = bpy.data.materials.new(img.name + ("_ref" if alpha < 1 else ""))
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Roughness"].default_value = 0.8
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
    mat.diffuse_color = (*(tint or (1, 1, 1)), alpha)  # solid-mode colour
    cache[key] = mat
    return mat


def skinned_mesh(name, model, world_of_bone, bone_name_of, keep, alpha=1.0, scale=1.0):
    verts, faces, uvs, groups, mats, mat_list = [], [], [], [], [], []
    cache = {}
    for bp in model.bodyparts:
        if not bp.models:
            continue
        for me in bp.models[0].meshes:
            ti = model.skinfamilies[0][me.skinref]
            tex = model.textures[ti]
            if not keep(tex):
                continue
            mat = material(model, ti, cache, alpha)
            if mat not in mat_list:
                mat_list.append(mat)
            for tri in me.triangles:
                bn = [bone_name_of(v.bone) for v in tri]
                if any(n is None for n in bn):
                    continue
                base = len(verts)
                for v, n in zip(tri, bn):
                    w = world_of_bone(v.bone)
                    verts.append(tuple(w[:3, :3] @ (np.array(v.pos) * scale) + w[:3, 3]))
                    uvs.append((v.s / tex.width, 1.0 - v.t / tex.height))
                    groups.append(n)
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
        vg = obj.vertex_groups.get(n) or obj.vertex_groups.new(name=n)
        vg.add([vi], 1.0, "REPLACE")
    obj.parent = arm_obj
    mod = obj.modifiers.new("armature", "ARMATURE")
    mod.object = arm_obj
    return obj


wnames = [b.name for b in weapon.bones]
# the weapon (without the anchor triangles on arms bones)
skinned_mesh("weapon_mesh", weapon, lambda b: rest_world[b], lambda b: None if wnames[b].startswith("arms_") else wnames[b],
             lambda t: True)
# our arms, posed on the weapon's arms_* bones
widx = {n: i for i, n in enumerate(wnames)}
skinned_mesh("arms", arms, lambda b: rest_world[widx[arms.bones[b].name]],
             lambda b: arms.bones[b].name if arms.bones[b].name in widx else None, lambda t: True)
# the pack's own arms (hand textures of the source), on the same-named rig bones, scaled like the weapon
src_world = source.world_transforms(source.bind_pose())
pos_src = np.array([src_world[source.bone_index(n)][:3, 3] for n in wnames if source.bone_index(n) >= 0])
pos_out = np.array([rest_world[widx[n]][:3, 3] for n in wnames if source.bone_index(n) >= 0])
scale = float(np.linalg.norm(pos_out - pos_out.mean(0)) / max(np.linalg.norm(pos_src - pos_src.mean(0)), 1e-6))
words = ("hand", "glove", "finger", "view_skin", "sleeve", "thumb", "arm")
pack = skinned_mesh("pack_arms", source,
                    lambda b: rest_world[widx[source.bones[b].name]] if source.bones[b].name in widx else np.eye(4),
                    lambda b: source.bones[b].name if source.bones[b].name in widx else None,
                    lambda t: any(w in t.name.lower() for w in words), alpha=0.35, scale=scale)
pack.show_wire = True
pack.hide_render = True

# --- camera and lights -------------------------------------------------------------------
cam = bpy.data.objects.new("eye", bpy.data.cameras.new("eye"))
scene.collection.objects.link(cam)
scene.camera = cam
cam.data.sensor_fit = "VERTICAL"
cam.data.angle = math.radians(73.74)
cam.data.clip_start = 1.0
cam.rotation_euler = (math.pi / 2, 0, -math.pi / 2)  # look down +X, +Z up
scene.render.resolution_x, scene.render.resolution_y = 3440, 1440
for name, loc, e in (("key", (-10, -30, 40), 20000), ("fill", (-10, 40, 10), 7000)):
    ld = bpy.data.lights.new(name, "POINT")
    ld.energy = e
    lo = bpy.data.objects.new(name, ld)
    lo.location = loc
    scene.collection.objects.link(lo)

# --- the save script --------------------------------------------------------------------
arm_obj["roster"] = ROSTER
arm_obj["weapon"] = NAME
SAVE = '''"""Save the arms_* bones as they are posed now into the roster (arm_overrides).

Run with Alt+P in this editor (or the Run Script button). Then rebuild the weapon:
    python tools/viewmodels/build.py <roster.json> --only <weapon>
"""
import json
import bpy

arm = bpy.data.objects["weapon"]
roster, name = arm["roster"], arm["weapon"]
cfg = json.load(open(roster, encoding="utf-8"))
entry = next(w for w in cfg["weapons"] if w["output"] == name)
over = entry.setdefault("arm_overrides", {})
changed = 0
for pb in arm.pose.bones:
    if not pb.name.startswith("arms_") or pb.name.endswith("_bend"):
        continue
    # the elbow is automatic unless its constraints are switched off (then it is saved as posed)
    if pb.name.endswith("_elbow") and any(not c.mute for c in pb.constraints):
        over.pop(pb.name, None)
        continue
    b = pb.bone
    rest_rel = b.parent.matrix_local.inverted() @ b.matrix_local if b.parent else b.matrix_local.copy()
    L = rest_rel @ pb.matrix_basis
    if pb.name.endswith("_elbow"):  # as it shows (the constraints placed it), relative to its parent
        L = (arm.pose.bones[b.parent.name].matrix.inverted() @ pb.matrix) if b.parent else pb.matrix.copy()
    pos, rot = L.to_translation(), L.to_euler("XYZ")
    if pb.matrix_basis.is_identity and pb.name not in over and not pb.name.endswith("_elbow"):
        continue
    over[pb.name] = [b.parent.name if b.parent else "", *[round(x, 5) for x in pos], *[round(x, 6) for x in rot]]
    changed += 1
json.dump(cfg, open(roster, "w", encoding="utf-8"), indent=2)
print(f"saved {changed} arm bones to {roster} ({name})")
'''
txt = bpy.data.texts.new("save_arm_offsets")
txt.from_string(SAVE)
readme = bpy.data.texts.new("README")
readme.from_string(__doc__)

scene.frame_set(1)
bpy.ops.wm.save_as_mainfile(filepath=OUT)
print(f"wrote {OUT}: {len(weapon.sequences)} sequences, {scene.frame_end} frames, pack arms scale {scale:.3f}")
