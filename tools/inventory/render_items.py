"""Render inventory icons and turntable sheets in Blender.

    blender -b -P tools/inventory/render_items.py -- <render.json> [--only name ...] [--preview]

render.json (paths relative to its own folder):
{
  "meshes": "build/render",                    // OBJ files from extract_models.py
  "output": "../../../HungerRedux/gfx/inventory",
  "icon_size": 256,                            // the sheet always has the size the game reads: 32 frames of 256, 8 in a row
  "items": [ { "name": "colt1902", "mesh": "w_colt1902", "rot": [0, 0, 0], "zoom": 1.0, "metal": 0.4 } ]
}

Meshes come laid flat (long axis +Y, side normal +Z). Items are presented in
profile: long axis to screen right, side facing the camera; "rot" adds degrees
(X, Y, Z in the presentation frame: X turns the top toward the camera, Y rolls
in the picture plane, Z spins about the vertical axis). "icon_roll" tilts the
icon only (degrees in the picture plane); "flip" [x, y, z] degrees turns the
model in place for both icon and turntable; "spin_rot" [x, y, z] degrees turns the
model for the turntable only, "icon_yaw" turns it (default -32). "spin_fov" widens the turntable lens (default 28).

Writes <output>/<name>.png (icon: three-quarter view, transparent) and
<output>/<name>_spin.png (frames x frame_size squares, columns wide; frame i
is rotated i/frames of a turn about the vertical axis). --preview writes
<output>/_preview/<name>.png contact images only.
"""

import json
import math
import os
import sys

import bpy
from mathutils import Euler, Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
config_path = os.path.abspath(argv[0])
only = []
preview = "--preview" in argv
if "--only" in argv:
    i = argv.index("--only") + 1
    while i < len(argv) and not argv[i].startswith("--"):
        only.append(argv[i])
        i += 1

root = os.path.dirname(config_path)
cfg = json.load(open(config_path, encoding="utf-8"))
mesh_dir = os.path.normpath(os.path.join(root, cfg["meshes"]))
out_dir = os.path.normpath(os.path.join(root, cfg["output"]))
os.makedirs(out_dir, exist_ok=True)

ICON = cfg.get("icon_size", 256)
FRAME, FRAMES, COLUMNS = 256, 32, 8  # SPIN_* in sdk/cl_dll/hud_inventory.cpp. Another sheet shows pieces of several frames
SUPERSAMPLE = 2


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE" if "BLENDER_EEVEE" in {e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items} else "BLENDER_EEVEE_NEXT"
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.render.resolution_percentage = 100
    world = bpy.data.worlds.new("world")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.020, 0.022, 0.026, 1.0)
    bg.inputs[1].default_value = 1.0
    return scene


def add_light(name, kind, loc, energy, color, size=1.0):
    data = bpy.data.lights.new(name, kind)
    data.energy = energy
    data.color = color
    if kind == "AREA":
        data.size = size
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = loc
    direction = Vector((0, 0, 0)) - Vector(loc)
    obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    return obj


def import_mesh(path, metal):
    before = set(bpy.data.objects)
    glb = path.lower().endswith(".glb")
    if glb:
        bpy.ops.import_scene.gltf(filepath=path)
    else:
        bpy.ops.wm.obj_import(filepath=path, forward_axis="Y", up_axis="Z")
    objs = [o for o in bpy.data.objects if o not in before and o.type == "MESH" and not (glb and o.name.startswith("Icosphere"))]
    if glb:  # as it stands in its file, without bones, and laid flat: longest side along Y, thinnest along Z
        bpy.context.view_layer.update()
        for o in objs:
            m = o.matrix_world.copy()
            o.modifiers.clear()
            o.parent = None
            o.data = o.data.copy()
            o.data.transform(m)
            o.matrix_world = Matrix()
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    if len(objs) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    # normalize: longest side 2 units, so lights and camera work in fixed units
    if glb:
        size = [max(v.co[i] for v in obj.data.vertices) - min(v.co[i] for v in obj.data.vertices) for i in range(3)]
        thin, middle, long = sorted(range(3), key=lambda i: size[i])
        rows = [[1.0 if c == i else 0.0 for c in range(3)] for i in (middle, long, thin)]
        flat = Matrix(rows)
        if flat.determinant() < 0:
            flat[0] = -flat[0]
        obj.data.transform(flat.to_4x4())
        bpy.context.view_layer.update()
    dims = obj.dimensions
    obj.data.transform(Matrix.Scale(2.0 / max(dims), 4))
    # studio models are faceted per smoothing group already; keep the authored normals
    for mat in obj.data.materials:
        if not mat or not mat.use_nodes:
            continue
        nodes = mat.node_tree.nodes
        bsdf = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
        tex = next((n for n in nodes if n.type == "TEX_IMAGE"), None)
        if bsdf is None:
            continue
        bsdf.inputs["Roughness"].default_value = 0.55
        bsdf.inputs["Metallic"].default_value = metal
        if tex is not None and tex.image is not None and "chrome" in tex.image.name.lower():
            # GoldSrc chrome textures are reflection maps (the game sweeps them with the
            # view, the UVs mean nothing): use their average colour as polished metal
            px = list(tex.image.pixels)
            n = max(len(px) // 4, 1)
            avg = [sum(px[c::4]) / n for c in range(3)]
            for link in list(bsdf.inputs["Base Color"].links):
                mat.node_tree.links.remove(link)
            bsdf.inputs["Base Color"].default_value = (*[min(1.0, c * 1.6) for c in avg], 1.0)
            bsdf.inputs["Metallic"].default_value = 0.85
            bsdf.inputs["Roughness"].default_value = 0.3
            continue
        if tex is not None:
            tex.interpolation = "Linear"
            mat.node_tree.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
            if hasattr(mat, "blend_method"):
                mat.blend_method = "CLIP" if hasattr(mat, "alpha_threshold") else mat.blend_method
    return obj


def present(obj, rot):
    """Laid-flat mesh -> profile view: long axis +X, side normal -Y (to camera)."""
    # columns: images of the mesh X (grip side), Y (long), Z (side normal)
    base = Matrix(((0, 1, 0), (0, 0, -1), (-1, 0, 0)))
    extra = Euler([math.radians(a) for a in rot], "XYZ").to_matrix()
    obj.matrix_world = (extra @ base).to_4x4()
    bpy.context.view_layer.update()
    # center on the bounding box
    pts = [obj.matrix_world @ v.co for v in obj.data.vertices]
    lo = Vector([min(p[i] for p in pts) for i in range(3)])
    hi = Vector([max(p[i] for p in pts) for i in range(3)])
    center = (lo + hi) / 2
    pivot = bpy.data.objects.new("pivot", None)
    bpy.context.scene.collection.objects.link(pivot)
    obj.matrix_world = Matrix.Translation(-center) @ obj.matrix_world
    obj.parent = pivot
    radius = max((p - center).length for p in pts)
    return pivot, radius, hi - lo


def setup_camera(size, elevation, fov_deg, point_sets, margin=0.06, center=True):
    """Camera at a fixed elevation looking along +Y at the origin, at the closest
    distance where the perspective projection of every point of every set fits
    the square frame; with center, lens shift centres the projected extent."""
    cam_data = bpy.data.cameras.new("cam")
    cam_data.lens_unit = "FOV"
    cam_data.angle = math.radians(fov_deg)
    cam = bpy.data.objects.new("cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam
    el = math.radians(elevation)
    fwd = Vector((0, math.cos(el), -math.sin(el)))
    right = Vector((1, 0, 0))
    up = right.cross(fwd)
    if up.z < 0:
        up = -up
    up.normalize()
    t = math.tan(math.radians(fov_deg) / 2)
    pts = [(p.dot(right), p.dot(up), p.dot(fwd)) for ps in point_sets for p in ps]
    radius = max(math.sqrt(r * r + u * u + f * f) for r, u, f in pts)

    def extent(dist):
        xs = [r / (dist + f) for r, u, f in pts]
        ys = [u / (dist + f) for r, u, f in pts]
        return min(xs), max(xs), min(ys), max(ys)

    def fits(dist):
        x0, x1, y0, y1 = extent(dist)
        limit = 2 * t * (1 - margin)
        if center:
            return x1 - x0 <= limit and y1 - y0 <= limit
        return max(-x0, x1, -y0, y1) <= t * (1 - margin)

    lo, hi = radius * 1.05, radius * 400
    for _ in range(60):
        mid = (lo + hi) / 2
        lo, hi = (lo, mid) if fits(mid) else (mid, hi)
    dist = hi
    if center:
        x0, x1, y0, y1 = extent(dist)
        cam_data.shift_x = (x0 + x1) / 2 / (2 * t)
        cam_data.shift_y = (y0 + y1) / 2 / (2 * t)
    cam.location = -fwd * dist
    cam.rotation_euler = (math.pi / 2 - el, 0, 0)
    cam_data.clip_start = dist * 0.02
    cam_data.clip_end = dist * 6
    scene = bpy.context.scene
    scene.render.resolution_x = size * SUPERSAMPLE
    scene.render.resolution_y = size * SUPERSAMPLE
    return cam, dist


def object_points(obj, pivot, yaw, roll=0.0):
    pivot.rotation_euler = (0, roll, yaw)
    bpy.context.view_layer.update()
    mw = obj.matrix_world
    verts = obj.data.vertices
    step = max(1, len(verts) // 4000)
    return [mw @ verts[i].co for i in range(0, len(verts), step)]


def lights(dist):
    s = dist
    k = s * s  # keep irradiance at the object independent of camera distance
    add_light("key", "AREA", (-0.9 * s, -1.0 * s, 1.1 * s), 60 * k, (1.0, 0.93, 0.82), size=s * 0.6)
    add_light("fill", "AREA", (1.2 * s, -0.8 * s, -0.2 * s), 14 * k, (0.70, 0.78, 1.0), size=s * 0.8)
    add_light("rim", "AREA", (0.4 * s, 1.3 * s, 0.9 * s), 70 * k, (0.85, 0.95, 1.0), size=s * 0.4)


def render_to(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def downsample(src, dst, size):
    img = bpy.data.images.load(src)
    img.scale(size, size)
    img.filepath_raw = dst
    img.file_format = "PNG"
    img.save()
    bpy.data.images.remove(img)


def build_sheet(frame_paths, dst):
    import numpy as np  # bundled with Blender
    rows = math.ceil(len(frame_paths) / COLUMNS)
    sheet = np.zeros((rows * FRAME, COLUMNS * FRAME, 4), dtype=np.float32)
    for i, p in enumerate(frame_paths):
        img = bpy.data.images.load(p)
        img.scale(FRAME, FRAME)
        px = np.array(img.pixels[:], dtype=np.float32).reshape(FRAME, FRAME, 4)
        bpy.data.images.remove(img)
        r, c = divmod(i, COLUMNS)
        # Blender pixel rows run bottom-up; the sheet is assembled bottom-up as well
        y0 = (rows - 1 - r) * FRAME
        sheet[y0:y0 + FRAME, c * FRAME:(c + 1) * FRAME] = px
    out = bpy.data.images.new("sheet", COLUMNS * FRAME, rows * FRAME, alpha=True)
    out.pixels = sheet.ravel()
    out.filepath_raw = dst
    out.file_format = "PNG"
    out.save()
    bpy.data.images.remove(out)


tmp = cfg.get("frames_dir") or os.path.join(root, "build", "frames")
os.makedirs(tmp, exist_ok=True)
for item in cfg["items"]:
    if only and item["name"] not in only:
        continue
    name = item["name"]
    reset_scene()
    obj = import_mesh(os.path.join(mesh_dir, item["mesh"] + ("" if item["mesh"].lower().endswith(".glb") else ".obj")), item.get("metal", 0.35))
    pivot, radius, size = present(obj, item.get("rot", [0, 0, 0]))
    if "flip" in item:  # icon and turntable: e.g. [180, 0, 0] turns it right side up
        bpy.context.view_layer.update()
        obj.matrix_basis = Euler([math.radians(v) for v in item["flip"]], "XYZ").to_matrix().to_4x4() @ obj.matrix_basis
    elevation = item.get("elevation", 12.0)

    # icon: three-quarter perspective that fills the square (RE style)
    yaw = math.radians(item.get("icon_yaw", -32.0))
    roll = math.radians(item.get("icon_roll", 0.0))  # in the picture plane: long guns go diagonal
    cam, dist = setup_camera(ICON, item.get("icon_elevation", 24.0), item.get("icon_fov", 34.0),
                             [object_points(obj, pivot, yaw, roll)], margin=item.get("icon_margin", 0.06))
    lights(dist)
    pivot.rotation_euler = (0, roll, yaw)
    hi = os.path.join(tmp, f"{name}_icon_hi.png")
    render_to(hi)
    icon_path = os.path.join(out_dir, "_preview" if preview else "", f"{name}.png")
    os.makedirs(os.path.dirname(icon_path), exist_ok=True)
    downsample(hi, icon_path, ICON)
    if preview:
        print(f"{name}: preview icon")
        continue

    # turntable: constant elevation, full turn about the vertical axis
    bpy.data.objects.remove(cam)
    if "spin_rot" in item:  # turntable only: e.g. [180, 0, 0] turns it right side up
        pivot.rotation_euler = (0, 0, 0)
        bpy.context.view_layer.update()
        obj.matrix_basis = Euler([math.radians(a) for a in item["spin_rot"]], "XYZ").to_matrix().to_4x4() @ obj.matrix_basis
    sets = [object_points(obj, pivot, 2 * math.pi * f / 12) for f in range(12)]
    cam, dist = setup_camera(FRAME, elevation, item.get("spin_fov", 28.0), sets, margin=item.get("spin_margin", 0.08), center=False)
    frames = []
    for f in range(FRAMES):
        pivot.rotation_euler = (0, 0, 2 * math.pi * f / FRAMES)
        p = os.path.join(tmp, f"{name}_{f:02d}.png")
        render_to(p)
        frames.append(p)
    build_sheet(frames, os.path.join(out_dir, f"{name}_spin.png"))
    print(f"{name}: icon + {FRAMES} frame turntable")
