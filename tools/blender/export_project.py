"""Writes the map of a Blender project. Started by tools/blender_map.py:

blender -b project.blend -P export_project.py -- world.glb [cursor]      cursor: the player starts at the 3D cursor
"""
import sys

import bpy
from mathutils import Matrix, Vector

target, *options = sys.argv[sys.argv.index('--') + 1:]
scene = bpy.context.scene
if bpy.context.mode != 'OBJECT':
    bpy.ops.object.mode_set(mode='OBJECT')
for ob in list(scene.objects):
    if 'skip' in ob or any(c.name.startswith('notes') for c in ob.users_collection):
        bpy.data.objects.remove(ob)
if 'cursor' in options:
    start = next(o for o in scene.objects if o.get('classname') == 'info_player_start')
    start.matrix_world = Matrix.Translation(scene.cursor.location + Vector((0, 0, 40 * 0.0254)))
    bpy.context.view_layer.update()
bpy.ops.export_scene.gltf(filepath=target, export_format='GLB', export_extras=True, export_lights=True, export_apply=True, export_animations=False,
                          export_yup=True, use_visible=False, use_renderable=False, export_import_convert_lighting_mode='SPEC')
print(f'EXPORTED {len(scene.objects)} objects')
