"""The test map for fire: a yard at night with everything that burns and everything that puts it out.

    blender -b --factory-startup -P tools/fire/room.py -- <folder>/HungerRedux/maps/firetest/world.glb

Units of the game; X forward (east), Y left (north), Z up. The materials have the names of textures of the
mod and no pictures, the game takes them from its .wad files. What is where: docs/fire.md.
"""
import bpy, math, os, sys

out = sys.argv[sys.argv.index('--') + 1]
bpy.ops.wm.read_factory_settings(use_empty=True)
U = 0.0254
SIZE = {'nm_outside7': (256, 192), 'nm_conc2': (80, 80), 'nm_conc1': (80, 80), 'nm_wood7': (128, 256), 'nm_wood29': (128, 128), 'nm_wood13': (128, 64),
        'nm_floor1': (64, 144), 'nm_bricks3': (176, 256), 'crate05': (64, 64), 'nm_roof1': (80, 64), 'nm_metal1': (64, 64), 'nm_farm02': (128, 128), 'nm_rock1': (64, 64)}


def game(x, y, z):
    return (y * U, -x * U, z * U)


materials = {}


def material(name):
    if name not in materials:
        m = materials[name] = bpy.data.materials.new(name)
        m.use_nodes = True
        m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (.3, .3, .3, 1)
    return materials[name]


def mesh(name, points, faces, mat, origin=(0, 0, 0), fit=None, **keys):
    me = bpy.data.meshes.new(name)
    me.from_pydata([game(*(p[i] - origin[i] for i in range(3))) for p in points], [], faces)
    me.materials.append(material(mat))
    uv = me.uv_layers.new()
    w, h = fit or SIZE.get(mat, (64, 64))
    for poly in me.polygons:
        n = [abs(c) for c in poly.normal]
        axis = n.index(max(n))
        for l in poly.loop_indices:
            c = me.vertices[me.loops[l].vertex_index].co / U
            a, b = (c.y, c.z) if axis == 0 else (c.x, c.z) if axis == 1 else (c.x, c.y)
            uv.data[l].uv = (a / w, b / h)
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    o.location = game(*origin)
    for k, v in keys.items():
        o[k] = v
    return o


def box(name, lo, hi, mat, inside=False, skip='', **keys):
    (a, b, c), (d, e, f) = lo, hi
    p = [(a, b, c), (d, b, c), (d, e, c), (a, e, c), (a, b, f), (d, b, f), (d, e, f), (a, e, f)]
    q = {'bottom': (3, 2, 1, 0), 'top': (4, 5, 6, 7), 'south': (0, 1, 5, 4), 'east': (1, 2, 6, 5), 'north': (2, 3, 7, 6), 'west': (3, 0, 4, 7)}
    return mesh(name, p, [tuple(reversed(v)) if inside else v for k, v in q.items() if k not in skip.split()], mat, keys.pop('origin', (0, 0, 0)), **keys)


def flat(name, x0, y0, x1, y1, z, mat):
    return mesh(name, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], [(0, 1, 2, 3)], mat)


def point(name, at, turn=0, **keys):
    o = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(o)
    o.location, o.rotation_euler = game(*at), (0, 0, math.radians(turn))
    for k, v in keys.items():
        o[k] = v


def thing(name, lo, hi, mat, **keys):
    """An object that can move or break; its origin is its middle."""
    box(name, lo, hi, mat, origin=tuple((a + b) / 2 for a, b in zip(lo, hi)), **keys)


# --- the yard
box('sky', (-800, -700, -8), (800, 700, 640), 'sky', inside=True, skip='bottom')
flat('grass', -780, -680, -60, -60, 0, 'nm_outside7')
flat('grass strip', -780, -60, -320, 160, 0, 'nm_outside7')
flat('path', -320, -60, -60, 160, 0, 'nm_conc2')
flat('north ground', -780, 160, 180, 680, 0, 'nm_conc2')
flat('middle ground', -60, -680, 180, 160, 0, 'nm_conc2')
flat('south ground', 180, -680, 780, 200, 0, 'nm_conc2')
flat('far ground', 180, 560, 780, 680, 0, 'nm_conc2')
flat('beside the pond', 580, 200, 780, 560, 0, 'nm_conc2')
for n, lo, hi in (('west', (-800, -700, 0), (-780, 700, 176)), ('east', (780, -700, 0), (800, 700, 176)), ('south', (-780, -700, 0), (780, -680, 176)), ('north', (-780, 680, 0), (780, 700, 176))):
    box(f'wall {n}', lo, hi, 'nm_bricks3', skip='bottom')

# --- the pond, 180..580 x 200..560, with a slope to walk in
box('pond', (180, 200, -88), (580, 560, 0), 'nm_rock1', inside=True, skip='top')
mesh('pond slope', [(180, 260, 0), (340, 260, -88), (340, 400, -88), (180, 400, 0)], [(0, 1, 2, 3)], 'nm_rock1')
box('water', (181, 201, -87), (579, 559, -10), '!nm_water3', classname='func_water', rendermode=2, renderamt=150, WaveHeight=1.0)

# --- the shed: a floor of boards, three wooden walls, half a roof
box('shed floor', (-700, 260, 0), (-320, 620, 8), 'nm_floor1', skip='bottom')
box('shed back', (-708, 260, 0), (-700, 620, 168), 'nm_wood7', skip='bottom')
box('shed north', (-700, 612, 8), (-320, 620, 168), 'nm_wood7', skip='bottom')
box('shed south', (-700, 260, 8), (-460, 268, 168), 'nm_wood7', skip='bottom')
box('shed roof', (-708, 440, 168), (-312, 628, 176), 'nm_wood13')
for x, y in ((-324, 268), (-324, 612)):
    box(f'post {x} {y}', (x - 6, y - 6, 8), (x + 6, y + 6, 168), 'nm_wood29', skip='bottom')
crate = dict(classname='func_breakable', material=1, health=30)
thing('crate 1', (-640, 540, 8), (-592, 588, 56), 'crate05', **crate)
thing('crate 2', (-584, 548, 8), (-536, 596, 56), 'crate05', **crate)
thing('crate 3', (-616, 544, 56), (-568, 592, 104), 'crate05', **crate)
thing('pushable', (-420, 340, 8), (-380, 380, 48), 'crate05', classname='func_pushable', health=40, material=1, friction=50)
box('loft fireproof', (-460, 560, 8), (-400, 612, 72), 'nm_wood29', skip='bottom')      # wood that a func_fire_zone keeps from burning
box('zone', (-466, 552, 4), (-394, 616, 80), 'trigger', classname='func_fire_zone', flammable='none')

# --- the garage: concrete, a roof, a puddle of fuel, a barrel
box('garage back', (720, -640, 0), (732, -220, 152), 'nm_conc1', skip='bottom')
box('garage south', (300, -652, 0), (732, -640, 152), 'nm_conc1', skip='bottom')
box('garage north', (300, -220, 0), (732, -208, 152), 'nm_conc1', skip='bottom')
box('garage roof', (300, -652, 152), (732, -208, 164), 'nm_conc1')
point('puddle', (470, -430, 12), classname='env_fuel', places=34, targetname='puddle')
point('trickle 1', (380, -400, 12), classname='env_fuel', places=6)
point('trickle 2', (330, -370, 12), classname='env_fuel', places=5)
thing('barrel', (610, -470, 0), (642, -438, 46), 'nm_metal1', classname='func_breakable', material=2, health=25, explodemagnitude=90, explosion='random')
box('switch', (296, -240, 40), (300, -224, 56), 'nm_metal1', classname='func_button', target='fire bin', wait=1, spawnflags=1)

# --- a fire that burns for ever, by the path
box('bin', (30, 236, 0), (66, 272, 34), 'nm_metal1', skip='bottom')
point('fire bin', (48, 254, 40), classname='env_fire', radius=0, burntime=0, targetname='fire bin', spawnflags=1, flammable='wood')

# --- who burns
for i, (x, y, turn) in enumerate(((-420, -250, 60), (-520, -420, 30), (-300, -460, 90))):
    point(f'zombie {i}', (x, y, 4), turn, classname='monster_zombie', targetname=f'zombie{i}')
point('executioner', (-640, -240, 4), 20, classname='monster_th_executioner', targetname='executioner')
point('dog', (-600, -600, 4), 45, classname='monster_th_dog', targetname='dog')

# --- the weather: it storms in the east half, it is dry in the west
box('to the storm', (200, -200, 0), (220, 190, 160), 'trigger', classname='trigger_weather', weather='thunderstorm', fade=2.0)
box('to the dry', (90, -680, 0), (110, 680, 160), 'trigger', classname='trigger_weather', weather='cloudy night', fade=2.0)

point('player', (-120, 40, 40), 180, classname='info_player_start')
for i in range(4):
    point(f'bottle {i}', (-200 + i * 26, 120, 10), i * 40, classname='weapon_molotov')
point('dynamite', (-90, 120, 10), 0, classname='weapon_tnt')


def light(name, at, energy, color):
    d = bpy.data.lights.new(name, 'POINT')
    d.energy, d.color = energy, color
    o = bpy.data.objects.new(name, d)
    bpy.context.collection.objects.link(o)
    o.location = game(*at)


light('garage lamp', (520, -430, 140), 60, (1, .82, .55))
light('shed lamp', (-520, 500, 150), 40, (1, .75, .45))
bpy.context.scene['skyname'] = 'cgs'
bpy.context.scene['message'] = 'Fire test'
os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=out, export_format='GLB', export_extras=True, export_lights=True)
