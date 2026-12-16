"""First-person preview renders of a view model (with the arms model merged on).

    blender -b -P tools/viewmodels/preview.py -- <v_weapon.mdl> <out.png> [--arms v_arms.mdl]
            [--frames seq:frame ...] [--size 640] [--fov 73.74] [--aspect 1.778] [--side]

Poses the weapon at each seq:frame (frame may be "end" or a fraction like 0.5),
merges the arms model onto it by bone name (as ref_gl does), and renders from
the eye (GoldSrc view space: +X forward, +Z up) with a vertical field of view
of 73.74 degrees (90 horizontal at 4:3). The frames are tiled into one sheet.
--side renders from the right of the model instead, to check depth.
"""

import math
import os
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import goldsrc_mdl as g  # noqa: E402

argv = sys.argv[sys.argv.index("--") + 1:]
src, out = argv[0], argv[1]


def opt(name, default=None, many=False):
    if name not in argv:
        return default
    i = argv.index(name) + 1
    if not many:
        return argv[i]
    vals = []
    while i < len(argv) and not argv[i].startswith("--"):
        vals.append(argv[i])
        i += 1
    return vals


arms_path = opt("--arms")
frames_spec = opt("--frames", ["idle:0"], many=True)
SIZE = int(opt("--size", "640"))
FOV = float(opt("--fov", "73.74"))
SIDE = "--side" in argv
ASPECT = float(opt("--aspect", str(16 / 9)))  # 2.389 for 21:9
LOOK = opt("--look")  # "x,y,z": orbit camera direction (from the model towards the camera)

weapon = g.read_mdl(src)
arms = g.read_mdl(arms_path) if arms_path else None


def texture_image(model, ti, cache):
    key = (id(model), ti)
    if key in cache:
        return cache[key]
    tex = model.textures[ti]
    pal = np.frombuffer(tex.palette, dtype=np.uint8).reshape(256, 3)
    idx = np.frombuffer(tex.pixels, dtype=np.uint8).reshape(tex.height, tex.width)
    rgba = np.dstack([pal[idx], np.full(idx.shape, 255, np.uint8)]).astype(np.float32) / 255.0
    if tex.flags & 0x40:
        rgba[idx == 255, 3] = 0.0
    img = bpy.data.images.new(f"t{len(cache)}", tex.width, tex.height, alpha=True)
    img.pixels = rgba[::-1].ravel()
    mat = bpy.data.materials.new(f"m{len(cache)}")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Roughness"].default_value = 0.7
    tn = nt.nodes.new("ShaderNodeTexImage")
    tn.image = img
    tn.interpolation = "Closest"
    nt.links.new(tn.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(tn.outputs["Alpha"], bsdf.inputs["Alpha"])
    cache[key] = mat
    return mat


def triangles(model, world_of_bone, skip_bone=lambda b: False):
    """-> list of (texture index, [(pos, uv) x3])"""
    res = []
    for bp in model.bodyparts:
        if not bp.models:
            continue
        for mesh in bp.models[0].meshes:
            ti = model.skinfamilies[0][mesh.skinref]
            tex = model.textures[ti]
            for tri in mesh.triangles:
                if any(skip_bone(v.bone) for v in tri):
                    continue
                vs = []
                for v in tri:
                    m = world_of_bone(v.bone)
                    vs.append((m[:3, :3] @ np.array(v.pos) + m[:3, 3], (v.s / tex.width, 1.0 - v.t / tex.height)))
                res.append((ti, vs))
    return res


def pose_of(spec):
    name, _, fr = spec.partition(":")
    seq = next((s for s in weapon.sequences if s.name == name), None)
    if seq is None:
        seq = weapon.sequences[int(name)]
    if fr in ("", None):
        f = 0
    elif fr == "end":
        f = seq.numframes - 1
    elif "." in fr:
        f = int(round(float(fr) * (seq.numframes - 1)))
    else:
        f = min(int(fr), seq.numframes - 1)
    return seq, f


def posed_groups(seq, f):
    world = weapon.world_transforms(seq.frames[0][f])
    groups = [(weapon, triangles(weapon, lambda b: world[b]))]
    if arms is not None:
        names = {b.name: i for i, b in enumerate(weapon.bones)}
        aw = arms.world_transforms(arms.bind_pose())

        def arm_world(b):
            i = names.get(arms.bones[b].name)
            return world[i] if i is not None else aw[b]
        groups.append((arms, triangles(arms, arm_world)))
    return groups


def build_scene(spec):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    engines = {e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items}
    scene.render.engine = "BLENDER_EEVEE" if "BLENDER_EEVEE" in engines else "BLENDER_EEVEE_NEXT"
    scene.render.resolution_x = SIZE
    scene.render.resolution_y = int(round(SIZE / ASPECT))
    scene.render.film_transparent = False
    scene.view_settings.view_transform = "Standard"
    w = bpy.data.worlds.new("w")
    scene.world = w
    w.use_nodes = True
    w.node_tree.nodes["Background"].inputs[0].default_value = (0.18, 0.2, 0.24, 1)
    w.node_tree.nodes["Background"].inputs[1].default_value = 1.0

    seq, f = pose_of(spec)
    groups = posed_groups(seq, f)
    cache = {}

    verts, faces, mats, uvs = [], [], [], []
    mat_list = []
    for model, ts in groups:
        for ti, vs in ts:
            mat = texture_image(model, ti, cache)
            if mat not in mat_list:
                mat_list.append(mat)
            base = len(verts)
            for p, uv in vs:
                verts.append(tuple(p))
                uvs.append(uv)
            faces.append((base, base + 1, base + 2))
            mats.append(mat_list.index(mat))
    me = bpy.data.meshes.new("vm")
    me.from_pydata(verts, [], faces)
    uvl = me.uv_layers.new()
    for poly in me.polygons:
        poly.material_index = mats[poly.index]
        for li in poly.loop_indices:
            uvl.data[li].uv = uvs[me.loops[li].vertex_index]
    for m in mat_list:
        me.materials.append(m)
    obj = bpy.data.objects.new("vm", me)
    scene.collection.objects.link(obj)

    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam.data.sensor_fit = "VERTICAL"
    cam.data.angle = math.radians(FOV)
    cam.data.clip_start = 0.5
    if LOOK:
        pts = np.array(verts)
        c = (pts.min(0) + pts.max(0)) / 2
        r = np.linalg.norm(pts.max(0) - pts.min(0))
        d = Vector([float(x) for x in LOOK.split(",")]).normalized()
        cam.location = Vector(c) + d * r * 1.6
        cam.rotation_euler = (Vector(c) - cam.location).to_track_quat("-Z", "Z" if abs(d.z) < 0.9 else "Y").to_euler()
        cam.data.angle = math.radians(40)
    elif SIDE:
        pts = np.array(verts)
        c = (pts.min(0) + pts.max(0)) / 2
        cam.location = Vector((c[0], c[1] - 60, c[2]))
        cam.rotation_euler = (Vector(c) - cam.location).to_track_quat("-Z", "Y").to_euler()
    else:
        cam.location = (0, 0, 0)
        cam.rotation_euler = Vector((1, 0, 0)).to_track_quat("-Z", "Y").to_euler()
    for name, loc, e in (("key", (-10, -30, 40), 2500), ("fill", (-10, 40, 10), 900), ("back", (60, 0, 30), 900)):
        ld = bpy.data.lights.new(name, "POINT")
        ld.energy = e * 8
        lo = bpy.data.objects.new(name, ld)
        lo.location = loc
        scene.collection.objects.link(lo)
    return scene


ANIM = opt("--anim")  # "seq[,seq...]": render every frame to <out>.mp4 (played at the sequence fps)
if ANIM:
    import subprocess
    import tempfile
    tmpdir = tempfile.mkdtemp()
    n = 0
    for name in ANIM.split(","):
        seq, _ = pose_of(name + ":0")
        scene = build_scene(name + ":0")
        me = bpy.data.objects["vm"].data
        step = max(1, int(round(seq.fps / 30)))  # 30 fps clips
        for fr in list(range(0, seq.numframes, step)) + [seq.numframes - 1] * 8:
            co = [c for _, ts in posed_groups(seq, fr) for _, vs in ts for p, _ in vs for c in p]
            me.vertices.foreach_set("co", co)
            me.update()
            scene.render.filepath = os.path.join(tmpdir, f"f{n:05d}.png")
            bpy.ops.render.render(write_still=True)
            n += 1
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", "30", "-i", os.path.join(tmpdir, "f%05d.png"),
                    "-pix_fmt", "yuv420p", "-vf", "scale=trunc(iw/2)*2:trunc(ih/2)*2", out], check=True)
    print(f"wrote {out}")
    sys.exit(0)

tiles = []
tmp = out + ".tile.png"
for spec in frames_spec:
    scene = build_scene(spec)
    scene.render.filepath = tmp
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(tmp)
    px = np.array(img.pixels[:]).reshape(img.size[1], img.size[0], 4)
    tiles.append(px)

cols = min(len(tiles), 3)
rows = (len(tiles) + cols - 1) // cols
h, w = tiles[0].shape[:2]
sheet = np.zeros((rows * h, cols * w, 4), np.float32)
for i, t in enumerate(tiles):
    r, c = divmod(i, cols)
    sheet[(rows - 1 - r) * h:(rows - r) * h, c * w:(c + 1) * w] = t
res = bpy.data.images.new("sheet", cols * w, rows * h, alpha=True)
res.pixels = sheet.ravel()
res.filepath_raw = out
res.file_format = "PNG"
res.save()
os.remove(tmp)
print("wrote", out)
