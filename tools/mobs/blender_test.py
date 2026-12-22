"""A plain creature for testing the .glb loader, made and exported the way somebody would in Blender.

    blender -b --factory-startup -P blender_test.py -- OUT.glb plain|scaled|tall|anims

plain has everything, scaled the same in centimetres under an armature of 0.01, tall has longer legs and only
one animation, anims only lends animations. See engine/Documentation/skeletal-animation.md.
"""
import bpy, sys, math, os
from mathutils import Vector, Euler
out, variant = sys.argv[sys.argv.index('--') + 1:][:2]
bpy.ops.wm.read_factory_settings(use_empty=True)
S = 100.0 if variant == 'scaled' else 1.0        # centimetres under an armature of scale 0.01
long = 1.3 if variant == 'tall' else 1.0         # the same skeleton with longer legs
C = bpy.context

# joints: name, parent, head, tail  (metres, Blender: Z up, facing -Y)
hip = 0.9 * long
J = [('root', None, (0,0,0), (0,0,.15)), ('hips', 'root', (0,0,hip), (0,0,hip+.2)), ('spine', 'hips', (0,0,hip+.2), (0,0,hip+.55)),
     ('head', 'spine', (0,0,hip+.6), (0,0,hip+.9))]
for s, x in (('L', 1), ('R', -1)):
    J += [(f'upper_arm.{s}', 'spine', (.22*x,0,hip+.5), (.5*x,0,hip+.5)), (f'forearm.{s}', f'upper_arm.{s}', (.5*x,0,hip+.5), (.8*x,0,hip+.5)),
          (f'thigh.{s}', 'hips', (.12*x,0,hip), (.12*x,0,hip*.52)), (f'shin.{s}', f'thigh.{s}', (.12*x,0,hip*.52), (.12*x,0,.08)),
          (f'foot.{s}', f'shin.{s}', (.12*x,0,.08), (.12*x,-.2,.03))]
arm = bpy.data.objects.new('Armature', bpy.data.armatures.new('Armature')); C.collection.objects.link(arm)
C.view_layer.objects.active = arm; bpy.ops.object.mode_set(mode='EDIT')
for n, p, h, t in J:
    b = arm.data.edit_bones.new(n); b.head = Vector(h)*S; b.tail = Vector(t)*S
    if p: b.parent = arm.data.edit_bones[p]
bpy.ops.object.mode_set(mode='OBJECT')
arm.scale = (1/S,)*3

def mat(name, color, image=None):
    m = bpy.data.materials.new(name); m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']; n.inputs['Base Color'].default_value = (*color, 1)
    if image:
        img = bpy.data.images.new(name, 64, 64)
        img.pixels = [v for y in range(64) for x in range(64) for v in ((.8,.5,.3,1) if (x//8+y//8) % 2 else (.35,.15,.1,1))]
        img.filepath_raw = os.path.join(os.path.dirname(out), f'{name}.{image.lower()}'); img.file_format = 'JPEG' if image == 'JPG' else 'PNG'; img.save()
        img = bpy.data.images.load(img.filepath_raw)
        t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = img; m.node_tree.links.new(t.outputs[0], n.inputs['Base Color'])
    return m
skin, cloth, eye = mat('skin', (.5,.5,.5), 'JPG'), mat('cloth', (.05,.12,.4)), mat('eye', (.9,.05,.02))

def limb(name, bones, r, m):
    """a tube along the bones with smooth weights at the joints"""
    pts = []
    for i, b in enumerate(bones):
        h, t = Vector(next(j for j in J if j[0]==b)[2]), Vector(next(j for j in J if j[0]==b)[3])
        for k in range(6 + (i == len(bones)-1)): pts.append((h.lerp(t, k/6), i, k/6))
    d = (pts[-1][0]-pts[0][0]).normalized(); u = d.orthogonal().normalized(); w = d.cross(u)
    n = 14; V, F, W = [], [], []
    for p, i, k in pts:
        for a in range(n):
            q = 2*math.pi*a/n; V.append((p+(u*math.cos(q)+w*math.sin(q))*r)*S)
            ws = {bones[i]: 1.0}
            if k > .6 and i+1 < len(bones): f=(k-.6)*1.2; ws = {bones[i]: 1-f, bones[i+1]: f}
            if k < .4 and i > 0: f=(.4-k)*1.2; ws = {bones[i]: 1-f, bones[i-1]: f}
            W.append(ws)
    for j in range(len(pts)-1):
        for a in range(n): F.append((j*n+a, j*n+(a+1)%n, (j+1)*n+(a+1)%n, (j+1)*n+a))
    F += [tuple(reversed(range(n))), tuple(range(len(V)-n, len(V)))]
    me = bpy.data.meshes.new(name); me.from_pydata(V, [], F); me.materials.append(m); me.uv_layers.new()
    for l in me.loops: me.uv_layers[0].data[l.index].uv = ((l.vertex_index % n)/n, (l.vertex_index // n)/6)
    for p in me.polygons: p.use_smooth = len(p.vertices) == 4
    o = bpy.data.objects.new(name, me); C.collection.objects.link(o)
    for i, ws in enumerate(W):
        for b, f in ws.items(): (o.vertex_groups.get(b) or o.vertex_groups.new(name=b)).add([i], f, 'REPLACE')
    o.parent = arm; o.modifiers.new('Armature', 'ARMATURE').object = arm
limb('body', ['hips','spine'], .19, cloth); limb('skull', ['head'], .13, skin)
for s in 'LR':
    limb(f'arm.{s}', [f'upper_arm.{s}', f'forearm.{s}'], .06, skin); limb(f'leg.{s}', [f'thigh.{s}', f'shin.{s}'], .085, cloth); limb(f'shoe.{s}', [f'foot.{s}'], .06, skin)
# a rigid part hung on a bone, without weights
me = bpy.data.meshes.new('eye'); bpy_v = [(x*.03,y*.03,z*.03) for x in(-1,1) for y in(-1,1) for z in(-1,1)]
me.from_pydata([Vector(v)*S for v in bpy_v], [], [(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]); me.materials.append(eye); me.uv_layers.new()
e = bpy.data.objects.new('eye', me); C.collection.objects.link(e); e.parent = arm; e.parent_type = 'BONE'; e.parent_bone = 'head'
C.view_layer.update(); e.matrix_world = arm.matrix_world @ __import__('mathutils').Matrix.Translation(Vector((0,-.14,hip+.78))*S)

arm.animation_data_create()
def action(name, seconds, pose, steps=16):
    a = bpy.data.actions.new(name); a.use_fake_user = True; arm.animation_data.action = a
    for k in range(steps+1):
        t = k/steps; f = 1 + t*seconds*24
        for pb in arm.pose.bones: pb.rotation_mode = 'XYZ'; pb.rotation_euler = (0,0,0); pb.location = (0,0,0)
        pose(arm.pose.bones, t)
        for pb in arm.pose.bones: pb.keyframe_insert('rotation_euler', frame=f); pb.keyframe_insert('location', frame=f)
    C.scene.frame_end = max(C.scene.frame_end, int(f))
def arms(b, l, r):
    b['upper_arm.L'].rotation_euler.x = 0; b['upper_arm.L'].rotation_euler.z = -1.3 ; b['upper_arm.R'].rotation_euler.z = 1.3
    b['forearm.L'].rotation_euler.z = l; b['forearm.R'].rotation_euler.z = r
def idle(b, t): arms(b, 0, 0); b['spine'].rotation_euler.x = .06*math.sin(2*math.pi*t)
def walk(b, t):
    arms(b, .4, -.4); q = 2*math.pi*t
    b['thigh.L'].rotation_euler.x = .5*math.sin(q); b['thigh.R'].rotation_euler.x = -.5*math.sin(q)
    b['shin.L'].rotation_euler.x = -.5*max(0, math.cos(q)); b['shin.R'].rotation_euler.x = -.5*max(0, -math.cos(q))
    b['root'].location = (0, 0, 1.2*t*S)      # walks away: 1.2 m each cycle
def attack(b, t): arms(b, 0, 0); b['upper_arm.R'].rotation_euler.z = 1.3-2.2*math.sin(math.pi*t); b['spine'].rotation_euler.x = -.4*math.sin(math.pi*t)
def die(b, t): arms(b, 0, 0); b['root'].rotation_euler.x = 1.5*min(1, t*1.3)**2
if variant == 'anims': action('wave', 1.0, lambda b, t: (arms(b,0,0), setattr(b['upper_arm.L'].rotation_euler, 'z', .9+.5*math.sin(4*math.pi*t))))
else: action('Idle', 2.0, idle)
if variant != 'tall': 
    if variant != 'anims': action('Attack', .8, attack); action('Death', 1.2, die)
    action('Walk', 1.0, walk)
bpy.ops.export_scene.gltf(filepath=out, export_format='GLB')
print('exported', out)
