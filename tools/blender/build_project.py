"""Makes a Blender project of maps that are not joined yet. Started by tools/blender_map.py:

blender -b --factory-startup -P build_project.py -- maps.glb project.blend
"""
import math
import sys

import bmesh
import bpy
from mathutils import Vector

UNIT = 0.0254           # metres: one unit of the game is one inch
COLORS = [(1, .35, .1, 1), (.15, .75, 1, 1), (.4, 1, .25, 1), (1, .3, .9, 1), (1, .9, .1, 1), (.6, .5, 1, 1), (.1, 1, .8, 1), (1, .6, .6, 1)]
# what is in the way while walls are edited
HIDDEN = ('triggers', 'paths', 'sounds', 'entities', 'texture frames', 'light switches')


def tidy(mesh):
    """The file has triangles that share nothing. Make faces of them again, which can be extruded and cut."""
    bm = bmesh.new()
    bm.from_mesh(mesh)
    before = len(bm.faces)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.02 * UNIT)
    bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(0.2), use_dissolve_boundaries=False, verts=bm.verts, edges=bm.edges,
                             delimit={'MATERIAL', 'UV', 'NORMAL'})
    for f in bm.faces:
        f.smooth = False
    bm.to_mesh(mesh)
    after = len(bm.faces)
    bm.free()
    return before, after


def split_off(ob, name, material):
    """The faces with one material as an object of their own"""
    slots = [i for i, m in enumerate(ob.data.materials) if m and m.name == material]
    if not slots or len(ob.data.materials) == 1:
        return None
    other = ob.copy()
    other.data = ob.data.copy()
    other.name = other.data.name = name
    for part, wanted in ((ob, False), (other, True)):
        bm = bmesh.new()
        bm.from_mesh(part.data)
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if (f.material_index in slots) != wanted], context='FACES')
        bm.to_mesh(part.data)
        bm.free()
    return other


def put(ob, collection):
    for c in list(ob.users_collection):
        c.objects.unlink(ob)
    collection.objects.link(ob)


def layer(collection, start=None):
    start = start or bpy.context.view_layer.layer_collection
    if start.collection == collection:
        return start
    for c in start.children:
        found = layer(collection, c)
        if found:
            return found


def main():
    source, target = sys.argv[sys.argv.index('--') + 1:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    bpy.ops.import_scene.gltf(filepath=source, import_shading='FLAT', merge_vertices=False)

    # lengths are shown as units of the game
    scene.unit_settings.system = 'IMPERIAL'
    scene.unit_settings.length_unit = 'INCHES'
    scene.unit_settings.use_separate = False

    roots = [o for o in scene.objects if o.parent is None]
    gates = {}
    faces = [0, 0]
    for number, root in enumerate(roots):
        name = root.name
        whole = bpy.data.collections.new(name)
        whole.color_tag = f'COLOR_0{number % 8 + 1}'
        scene.collection.children.link(whole)
        put(root, whole)
        root.empty_display_type = 'ARROWS'
        root.empty_display_size = 512 * UNIT
        root.show_name = root.show_in_front = True
        root.rotation_mode = 'XYZ'
        root.lock_rotation, root.lock_scale = (True,) * 3, (True,) * 3   # doors and monsters would still face the old way
        root['about'] = f'Move this object to move all of {name}'
        for group in list(root.children):
            kind = group.name.split(' of ')[0]
            part = bpy.data.collections.new(f'{name} {kind}')
            whole.children.link(part)
            put(group, part)
            group.hide_select = True            # move the map, not this
            group.empty_display_size = 0.01
            for ob in list(group.children_recursive):
                put(ob, part)
                if kind == 'world':
                    ob.name = ob.data.name = f'{name} {"invisible walls" if ob.name.startswith("invisible") else "walls"}'
                if ob.type == 'MESH':
                    if not ob.data.get('tidy'):
                        a, b = tidy(ob.data)
                        ob.data['tidy'] = 1
                        faces[0] += a
                        faces[1] += b
                elif ob.type == 'EMPTY':
                    ob.empty_display_type = 'CUBE' if kind == 'monsters' else 'PLAIN_AXES'
                    ob.empty_display_size = 16 * UNIT
                if 'gate' in ob:
                    gates.setdefault((ob['gate'], *sorted((name, ob['to']))), []).append((name, ob))
            if kind == 'world':
                # the sky is a box around everything, also below the ground
                edge = bpy.data.collections.new(f'{name} sky and invisible walls')
                whole.children.link(edge)
                for ob in list(part.objects):
                    if ob.name.endswith('invisible walls'):
                        put(ob, edge)
                    elif ob.type == 'MESH':
                        sky = split_off(ob, f'{name} sky', 'sky')
                        if sky:
                            edge.objects.link(sky)
                layer(edge).hide_viewport = True
            if kind in HIDDEN:
                layer(part).hide_viewport = True

    # which openings belong together: a colored line between them, which follows when a map is moved
    ways = bpy.data.collections.new('ways between the maps')
    scene.collection.children.link(ways)
    scene.collection.children.link(bpy.data.collections.new('notes (not in the game)'))
    for number, ((mark, *_), ends) in enumerate(sorted(gates.items())):
        if len(ends) != 2:
            continue
        color = COLORS[number % len(COLORS)]
        mesh = bpy.data.meshes.new(f'way {mark}')
        line = bpy.data.objects.new(f'way {mark}: {ends[0][0]} - {ends[1][0]}', mesh)
        ways.objects.link(line)
        bpy.context.view_layer.update()
        mesh.from_pydata([o.matrix_world.translation for _, o in ends], [(0, 1)], [])
        line.color = color
        line.show_in_front = True
        line.hide_select = True
        line['skip'] = 1
        for i, (_, ob) in enumerate(ends):
            ob.name = f'{mark} {ends[i][0]}'
            ob.empty_display_type = 'SPHERE'
            ob.empty_display_size = 40 * UNIT
            ob.color = color
            ob.show_name = ob.show_in_front = True
            line.vertex_groups.new(name=str(i)).add([i], 1, 'REPLACE')
            hook = line.modifiers.new(ob.name, 'HOOK')
            hook.object, hook.vertex_group = ob, str(i)
            hook.matrix_inverse = ob.matrix_world.inverted()

    for m in bpy.data.materials:
        m.use_backface_culling = True           # look into rooms from outside
        for n in m.node_tree.nodes if m.node_tree else ():
            if n.type == 'TEX_IMAGE':
                n.interpolation = 'Closest'
    for i in bpy.data.images:
        if not i.packed_file and i.has_data:
            i.pack()

    # the unseen sides of water would hide what is behind them. The game takes "trigger.001" for "trigger"
    unseen = bpy.data.materials.get('trigger')
    if unseen:
        glass = unseen.copy()
        glass.use_nodes = True
        image = bpy.data.images.new('nothing', 4, 4, alpha=True)
        image.pixels = [0.0] * 64
        image.pack()
        node = glass.node_tree.nodes.new('ShaderNodeTexImage')
        node.image = image
        glass.node_tree.nodes.active = node
        for ob in scene.objects:
            if ob.type == 'MESH' and ob.get('classname') == 'func_water':
                for slot in ob.material_slots:
                    if slot.material == unseen:
                        slot.material = glass

    for mesh in bpy.data.meshes:
        mesh.pop('tidy', None)

    # the view: textures without lamps, no fog at the far end
    everything = [o.matrix_world @ Vector(c) for o in scene.objects if o.type == 'MESH' and 'skip' not in o for c in o.bound_box]
    low = Vector([min(p[i] for p in everything) for i in range(3)])
    high = Vector([max(p[i] for p in everything) for i in range(3)])
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type != 'VIEW_3D':
                continue
            space = area.spaces.active
            space.clip_start, space.clip_end = 2 * UNIT, 100000 * UNIT
            space.shading.type = 'SOLID'
            space.shading.light = 'FLAT'
            space.shading.color_type = 'TEXTURE'
            space.shading.wireframe_color_type = 'OBJECT'
            space.shading.show_backface_culling = True
            space.overlay.show_relationship_lines = False
            space.overlay.grid_scale = 1
            view = space.region_3d
            view.view_location = (low + high) / 2
            view.view_distance = (high - low).length * 0.95
            view.view_rotation = Vector((0, -0.55, 0.83)).to_track_quat('Z', 'Y')
    tools = scene.tool_settings
    tools.use_snap = False
    tools.snap_elements = {'VERTEX'}
    tools.use_transform_correct_face_attributes = True      # textures stay in place when a wall is moved

    for ob in scene.objects:                # nothing selected: the first G would move all maps
        ob.select_set(False)
    bpy.context.view_layer.objects.active = None

    # File > Export > glTF 2.0 has the right settings, too
    scene['glTF2ExportSettings'] = {'export_format': 'GLB', 'export_extras': True, 'export_lights': True, 'export_apply': False, 'export_animations': False,
                                    'export_yup': True, 'use_visible': False, 'export_import_convert_lighting_mode': 'SPEC'}
    bpy.ops.wm.save_as_mainfile(filepath=target, compress=True)
    print(f'PROJECT {len(roots)} maps, {len(scene.objects)} objects, {faces[0]} triangles are {faces[1]} faces now, {len(gates)} ways')


main()
