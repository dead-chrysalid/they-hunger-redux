"""Pictures of a project, as in its 3D view. Started by tools/blender_map.py:

blender -b project.blend -P look.py -- folder [name x,y,z x,y,z ...]   from where to where, in inches as Blender shows them

Without places: everything from above.
"""
import sys

import bpy
from mathutils import Vector

UNIT = 0.0254


def main():
    folder, *places = sys.argv[sys.argv.index('--') + 1:]
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.render.resolution_x, scene.render.resolution_y = 1600, 900
    shading = scene.display.shading
    shading.light, shading.color_type, shading.show_backface_culling = 'FLAT', 'TEXTURE', True
    camera = bpy.data.objects.new('look', bpy.data.cameras.new('look'))
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.data.clip_end = 100000 * UNIT

    # lines and markers are not rendered: give the ways a thickness
    for ob in list(scene.objects):
        if 'skip' in ob and ob.type == 'MESH':
            ends = [m.object.matrix_world.translation for m in ob.modifiers if m.type == 'HOOK' and m.object]
            if len(ends) != 2:              # a marker was deleted: this way is done
                continue
            a, b = ends
            curve = bpy.data.curves.new('tube', 'CURVE')
            curve.dimensions, curve.bevel_depth = '3D', 24 * UNIT
            spline = curve.splines.new('POLY')
            spline.points.add(1)
            spline.points[0].co, spline.points[1].co = (*a, 1), (*b, 1)
            tube = bpy.data.objects.new('tube', curve)
            tube.color = ob.color
            m = bpy.data.materials.new('tube')
            m.diffuse_color = ob.color
            curve.materials.append(m)
            scene.collection.objects.link(tube)

    def shoot(name, at, to):
        camera.location = at
        camera.rotation_euler = (to - at).to_track_quat('-Z', 'Y').to_euler()
        scene.render.filepath = f'{folder}/{name}.png'
        bpy.ops.render.render(write_still=True)

    bpy.context.view_layer.update()
    for ob in scene.objects:            # as in the view
        ob.hide_render = not ob.visible_get()
    if places:
        for name, at, to in zip(*[iter(places)] * 3):
            shoot(name, *(Vector([float(v) * UNIT for v in p.split(',')]) for p in (at, to)))
        return
    corners = [o.matrix_world @ Vector(c) for o in scene.objects if o.type == 'MESH' and 'skip' not in o for c in o.bound_box]
    low, high = (Vector([f(p[i] for p in corners) for i in range(3)]) for f in (min, max))
    middle, size = (low + high) / 2, (high - low).length
    # as with View > Viewpoint > Top
    camera.data.type, camera.data.ortho_scale = 'ORTHO', max(high.x - low.x, (high.y - low.y) * 16 / 9) * 1.05
    camera.location, camera.rotation_euler = middle + Vector((0, 0, size)), (0, 0, 0)
    scene.render.filepath = f'{folder}/top.png'
    bpy.ops.render.render(write_still=True)


main()
