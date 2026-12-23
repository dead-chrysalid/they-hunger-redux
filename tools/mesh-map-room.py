"""The test room for maps made in Blender: stairs, slopes, a ladder, water, a door, a crate, a trigger, sky and a monster.

    blender -b --factory-startup -P mesh-map-room.py -- HungerRedux/maps/<name>/world.glb [far]

Everything is done the way somebody would by hand: objects, materials, custom properties, File > Export > glTF with
"Custom Properties" and "Punctual Lights". far moves the room 20000 units away, to test a large world.
See engine/Documentation/mesh-maps.md.
"""
import bpy, sys, os, math
out, *options = sys.argv[sys.argv.index('--') + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
U = 0.0254                                      # a game unit in metres
SHIFT = (20000, 20000, 0) if 'far' in options else (0, 0, 0)
tmp = bpy.app.tempdir

def game(x, y, z):
    """game units (X forward, Y left, Z up) to Blender metres (-Y forward, X left)"""
    return (y * U, -x * U, z * U)

def material(name, a, b=None, tiles=8):
    m = bpy.data.materials.new(name); m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']; n.inputs['Base Color'].default_value = (*a, 1)
    if b:
        img = bpy.data.images.new(name, 128, 128); k = 128 // tiles
        img.pixels = [v for y in range(128) for x in range(128) for v in ((*a, 1) if (x // k + y // k) % 2 else (*b, 1))]
        img.filepath_raw = os.path.join(tmp, name + '.png'); img.file_format = 'PNG'; img.save()
        t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(img.filepath_raw)
        m.node_tree.links.new(t.outputs[0], n.inputs['Base Color'])
    return m
floor = material('testfloor', (.45, .42, .38), (.30, .28, .25)); wall = material('testwall', (.55, .5, .42), (.5, .45, .37), 4)
wood = material('testwood', (.35, .2, .1), (.28, .16, .08), 16); metal = material('testmetal', (.4, .42, .45))
sky = material('sky', (.1, .1, .3)); water = material('!testwater', (.1, .25, .3), (.12, .3, .35)); trigger = material('trigger', (1, .5, 0)); clip = material('clip', (1, 0, 1))

def mesh(name, points, faces, mat, origin=(0, 0, 0), **keys):
    """points in game units, faces with their front side counter-clockwise, 64 units per repeat"""
    me = bpy.data.meshes.new(name)
    me.from_pydata([game(*(p[i] - origin[i] for i in range(3))) for p in points], [], faces); me.materials.append(mat)
    uv = me.uv_layers.new()
    for poly in me.polygons:
        n = [abs(c) for c in poly.normal]; axis = n.index(max(n))
        for l in poly.loop_indices:
            c = me.vertices[me.loops[l].vertex_index].co / U / 64
            uv.data[l].uv = (c.y, c.z) if axis == 0 else (c.x, c.z) if axis == 1 else (c.x, c.y)
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o)
    o.location = game(*(origin[i] + SHIFT[i] for i in range(3)))
    for k, v in keys.items(): o[k] = v
    return o

def box(name, lo, hi, mat, inside=False, skip='', **keys):
    (a, b, c), (d, e, f) = lo, hi
    p = [(a,b,c),(d,b,c),(d,e,c),(a,e,c),(a,b,f),(d,b,f),(d,e,f),(a,e,f)]
    q = {'bottom': (3,2,1,0), 'top': (4,5,6,7), 'right': (0,1,5,4), 'front': (1,2,6,5), 'left': (2,3,7,6), 'back': (3,0,4,7)}
    centre = keys.pop('origin', (0, 0, 0))
    return mesh(name, p, [tuple(reversed(v)) if inside else v for k, v in q.items() if k not in skip.split()], mat, centre, **keys)

def point(name, at, turn=0, **keys):
    o = bpy.data.objects.new(name, None); bpy.context.collection.objects.link(o)
    o.location = game(*(at[i] + SHIFT[i] for i in range(3))); o.rotation_euler = (0, 0, math.radians(turn))
    for k, v in keys.items(): o[k] = v

# the hall, 1024 x 768 x 384, with a pool in the floor and an opening to a small room in the front wall
box('hall walls', (-512, -384, 0), (512, 384, 384), wall, inside=True, skip='bottom top front')
mesh('front wall', [(512, y, z) for y, z in ((-384,0),(-32,0),(-32,112),(32,112),(32,0),(384,0),(384,384),(32,384),(-32,384),(-384,384))],
     [(0,9,8,1),(2,8,7,3),(4,7,6,5)], wall)
box('sky', (-512, -384, 0), (512, 384, 384), sky, inside=True, skip='bottom right front left back')
P = [(x, y, 0) for y in (-384, 64, 320, 384) for x in (-512, -448, -192, 512)]
mesh('hall floor', P, [(j*4+i, j*4+i+1, j*4+i+5, j*4+i+4) for j in range(3) for i in range(3) if (i, j) != (1, 1)], floor)
box('pool', (-448, 64, -128), (-192, 320, 0), floor, inside=True, skip='top')
box('water', (-447, 65, -127), (-193, 319, -8), water, classname='func_water', rendermode=2, renderamt=140, WaveHeight=1.0)
box('small room', (512, -128, 0), (768, 128, 160), wall, inside=True, skip='back')
mesh('small room front', [(512, y, z) for y, z in ((-128,0),(-32,0),(-32,112),(32,112),(32,0),(128,0),(128,160),(32,160),(-32,160),(-128,160))],
     [(0,1,8,9),(2,3,7,8),(4,5,6,7)], wall)
# stairs up to a platform: 8 steps of 16
for i in range(8): box(f'step {i}', (32 + i*24, -384, 0), (240, -256, 16*(i+1)), wood, skip='bottom front right')
box('platform', (240, -384, 0), (496, -224, 128), wood, skip='bottom right')
# ladder on the platform's side
box('ladder look', (360, -222, 0), (392, -220, 136), metal, solid=0)
box('ladder', (360, -224, 0), (392, -218, 140), trigger, classname='func_ladder')
# slopes: 30 degrees can be walked on, 50 can't
def wedge(name, x0, y0, y1, height, angle):
    x1 = x0 + height / math.tan(math.radians(angle))
    mesh(name, [(x0,y0,0),(x1,y0,0),(x1,y1,0),(x0,y1,0),(x0,y0,height),(x0,y1,height)], [(4,1,2,5),(0,1,4),(3,5,2),(3,0,4,5)], floor)
wedge('slope 30', -160, -384, -256, 96, 30); wedge('slope 50', -496, -384, -256, 96, 50)
box('pillar', (128, 160, 0), (160, 192, 384), wall, skip='top bottom').rotation_euler = (0, 0, 0)
r = 24; mesh('round pillar', [(300 + r*math.cos(a), 180 + r*math.sin(a), z) for z in (0, 384) for a in [i*math.pi/8 for i in range(16)]],
     [(i, (i+1) % 16, (i+1) % 16 + 16, i + 16) for i in range(16)], metal)
box('clip', (-64, 200, 0), (-32, 296, 96), clip)
box('door', (513, -32, 0), (519, 32, 112), wood, origin=(516, 0, 56), classname='func_door', angle=90, speed=100, wait=3, lip=4, movesnd=1, stopsnd=1)
box('crate', (0, 100, 0), (40, 140, 40), wood, origin=(20, 120, 20), classname='func_pushable', targetname='crate', health=30, material=1, friction=50)
box('trigger', (560, -128, 0), (700, 128, 100), trigger, classname='trigger_once', target='entered')
point('hello', (600, 0, 80), classname='game_text', targetname='entered', message='The trigger works', x=-1.0, y=.4, holdtime=3.0, color=(255, 255, 255), channel=1)
point('player', (-300, -100, 40), classname='info_player_start')
point('zombie', (400, 60, 4), 180, classname='monster_zombie', targetname='zombie')

def light(name, kind, at, energy, color, **more):
    d = bpy.data.lights.new(name, kind); d.energy = energy; d.color = color
    for k, v in more.items(): setattr(d, k, v)
    o = bpy.data.objects.new(name, d); bpy.context.collection.objects.link(o); o.location = game(*(at[i] + SHIFT[i] for i in range(3)))
    return o
light('hall lamp', 'POINT', (0, 0, 300), 400, (1, .75, .5)); light('room lamp', 'POINT', (640, 0, 130), 150, (.6, .8, 1))
light('pool spot', 'SPOT', (-320, 192, 360), 600, (.7, .9, 1), spot_size=math.radians(60), spot_blend=.3)
bpy.context.scene['skyname'] = 'desert'; bpy.context.scene['message'] = 'Mesh map test room'

os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=out, export_format='GLB', export_extras=True, export_lights=True)
