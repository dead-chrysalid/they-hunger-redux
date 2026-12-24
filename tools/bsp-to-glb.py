"""Turn an original map into a .glb that can be opened in Blender and played at once.

    python tools/bsp-to-glb.py they4                    # makes the map they4x
    python tools/bsp-to-glb.py they4 --name churchyard  # makes the map churchyard
    python tools/bsp-to-glb.py they4 they5 --join church    # both as one map: walk from one into the other
    python tools/bsp-to-glb.py all --out some/folder    # every map, as some/folder/<map>/world.glb

The original is not changed. What belongs to a map but is not in its .bsp goes into the .glb, too: the lights and objects
of the scene file (F10 editor), the items of pickups/<map>.txt, and mapfixes/<map>.txt. See docs/mesh-maps.md.
"""
import argparse
import io
import json
import math
import re
import struct
import subprocess
import sys
import time
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
from PIL import Image

import join_maps

UNIT = 0.0254                       # a game unit in metres
SCENE_UNIT = 0.025                 # the same for the renderer
WORLD_LIMIT = 131072.0
EMPTY, SOLID, WATER, SLIME, LAVA, SKY = -1, -2, -3, -4, -5, -6
LIQUID_SKIN = {WATER: -3, SLIME: -4, LAVA: -5}
PLAYER = np.array([16.0, 16.0, 36.0])   # half of the standing player, whose hull has the invisible walls
# as in mesh_map.c: from what the renderer gets (lumen) to what Blender's exporter writes (candela)
LAMP = 1000.0 / 255.0 * (255.0 / 100000.0) * 4.0 * math.pi
# the scene files and F10 count lamps for distances in game units
SCENE_LAMP = LAMP / SCENE_UNIT ** 2
SUN = 7000.0 / 255.0 * (255.0 / 7000.0)
INVISIBLE = {'aaatrigger', 'trigger', 'clip', 'null', 'nodraw'}
# these turn or ride around the origin: without an origin of their own it is that of the map
TURNING = {'func_rotating', 'func_door_rotating', 'func_rot_button', 'momentary_rot_button', 'func_pendulum', 'func_tank',
           'func_tanklaser', 'func_tankrocket', 'func_tankmortar', 'func_tracktrain', 'func_trackchange', 'func_trackautochange',
           'func_train', 'func_platrot'}
# keys that never hold the name of an entity
NOT_NAMES = {'classname', 'model', 'origin', 'angles', 'globalname', 'map', 'landmark', 'm_iszidle', 'm_iszplay', 'skyname', 'weather', 'loot', 'loot_easy', 'skill',
             'was', 'spawnobject', 'sentence'}
# keys whose value is the name of something else
CALLS = ('target', 'killtarget', 'master', 'm_iszentity', 'triggertarget', 'message', 'moveto', 'lightningstart', 'lightningend', 'entity', 'listener', 'changetarget', 'm_isznewtarget', 'm_iszaltname')
MANAGER_KEYS = {'classname', 'targetname', 'origin', 'angles', 'angle', 'spawnflags', 'master', 'wait', 'delay', 'style', 'globalname', 'skill', 'killtarget'}
# entities that are nowhere: it doesn't matter where in the map they were put
NOWHERE = ('multi_manager', 'multisource', 'trigger_relay', 'trigger_auto', 'trigger_changetarget', 'trigger_counter', 'env_global', 'game_', 'player_', 'info_target',
           'env_message', 'env_fade', 'env_shake', 'infodecal', 'target_cdaudio', 'light', 'aiscripted_sequence', 'scripted_', 'path_', 'info_teleport')
LAYOUT_ITEMS = {'item_adrenaline', 'item_healthkit', 'item_medkit', 'item_grenade', 'item_evilrat'}     # pickup_layout.cpp


def numbers(text):
    return [float(v) for v in re.findall(r'-?\d+\.?\d*(?:e-?\d+)?', text or '')]


# --- reading ---------------------------------------------------------------------------------------

class Wads:
    """The textures of all .wad files, by name."""

    def __init__(self, folders):
        self.where = {}
        for folder in folders:
            for path in sorted(folder.glob('*.wad')):
                data = path.read_bytes()
                magic, count, offset = struct.unpack_from('<4sii', data)
                if magic != b'WAD3':
                    continue
                for i in range(count):
                    at, _, _, kind, _, _, name = struct.unpack_from('<iiibbh16s', data, offset + i * 32)
                    name = name.split(b'\0')[0].decode('latin1').lower()
                    if kind == 0x43:
                        self.where.setdefault(name, (data, at))

    def find(self, name):
        return self.where.get(name.lower())


def picture(data, at, holes=None):
    """A texture of a .wad or .bsp as (width, height, PNG)."""
    name, width, height, *mips = struct.unpack_from('<16s6I', data, at)
    if not mips[0]:
        return width, height, None
    pixels = np.frombuffer(data, np.uint8, width * height, at + mips[0]).reshape(height, width)
    palette = np.frombuffer(data, np.uint8, 768, at + mips[3] + (width // 8) * (height // 8) + 2).reshape(256, 3)
    holes = name[:1] == b'{' if holes is None else holes
    rgba = np.full((height, width, 4), 255, np.uint8)
    rgba[..., :3] = palette[pixels]
    if holes:
        rgba[(pixels == 255) | (palette[pixels] == (0, 0, 255)).all(axis=2)] = 0      # some maps have the blue at another place
    file = io.BytesIO()
    Image.fromarray(rgba if holes else rgba[..., :3]).save(file, 'PNG', optimize=True)
    return width, height, file.getvalue()


class Bsp:
    def __init__(self, path):
        self.data = d = path.read_bytes()
        version, *lumps = struct.unpack_from('<31i', d)
        if version != 30:
            raise SystemExit(f'{path} is not a Half-Life map (version {version})')
        lump = lambda i: d[lumps[i * 2]:lumps[i * 2] + lumps[i * 2 + 1]]
        table = lambda i, kind: np.frombuffer(lump(i), np.dtype(kind))
        self.entities = [re.findall(r'"([^"]*)"\s+"([^"]*)"', e)
                         for e in re.findall(r'\{(.*?)\n\s*\}', lump(0).split(b'\0')[0].decode('latin1') + '\n', re.S)]
        self.planes = table(1, [('n', '<3f4'), ('d', '<f4'), ('type', '<i4')])
        self.normals, self.dists = self.planes['n'].astype(float), self.planes['d'].astype(float)
        self.points = table(3, '<3f4').astype(float)
        self.nodes = table(5, [('plane', '<i4'), ('children', '<2i2'), ('box', '<6i2'), ('first', '<u2'), ('count', '<u2')])
        self.texinfo = table(6, [('s', '<4f4'), ('t', '<4f4'), ('texture', '<i4'), ('flags', '<i4')])
        self.faces = table(7, [('plane', '<u2'), ('side', '<u2'), ('edge', '<i4'), ('edges', '<u2'), ('info', '<u2'), ('styles', '4u1'), ('light', '<i4')])
        self.clipnodes = table(9, [('plane', '<i4'), ('children', '<2i2')])
        self.leafs = table(10, [('contents', '<i4'), ('vis', '<i4'), ('box', '<6i2'), ('mark', '<u2'), ('marks', '<u2'), ('sound', '4u1')])
        self.edges = table(12, '<2u2')
        self.surfedges = table(13, '<i4')
        self.models = table(14, [('mins', '<3f4'), ('maxs', '<3f4'), ('origin', '<3f4'), ('head', '<4i4'), ('leafs', '<i4'), ('first', '<i4'), ('count', '<i4')])
        self.textures = []                      # (name, width, height, where it is stored)
        at = lumps[4]
        for offset in struct.unpack_from(f'<{struct.unpack_from("<i", d, at)[0]}i', d, at + 4):
            if offset < 0:
                self.textures.append(('', 64, 64, None))
                continue
            name, width, height, mip = struct.unpack_from('<16s3I', d, at + offset)
            self.textures.append((name.split(b'\0')[0].decode('latin1').lower(), width, height, (d, at + offset) if mip else None))

    def polygon(self, face):
        """The corners of a face, clockwise when seen from the front."""
        edges = self.surfedges[face['edge']:face['edge'] + face['edges']]
        return self.points[[self.edges[e][0] if e >= 0 else self.edges[-e][1] for e in edges]]


# --- the space inside of the trees ------------------------------------------------------------------

def cut(poly, normal, dist, epsilon=0.01):
    """The parts of a polygon in front of and behind a plane."""
    side = poly @ normal - dist
    if side.min() >= -epsilon:
        return poly, None
    if side.max() <= epsilon:
        return None, poly
    front, back = [], []
    for i in range(len(poly)):
        a, b, da, db = poly[i], poly[(i + 1) % len(poly)], side[i], side[(i + 1) % len(poly)]
        if da >= -epsilon:
            front.append(a)
        if da <= epsilon:
            back.append(a)
        if (da > epsilon and db < -epsilon) or (da < -epsilon and db > epsilon):
            middle = a + (b - a) * (da / (da - db))
            front.append(middle)
            back.append(middle)
    return np.array(front) if len(front) > 2 else None, np.array(back) if len(back) > 2 else None


def area(poly):
    return np.linalg.norm(np.cross(poly[1:-1] - poly[0], poly[2:] - poly[0]).sum(axis=0)) / 2


def sheet(normal, dist, size):
    """A big square on a plane, counter-clockwise when seen from where the normal points to."""
    up = np.array([0.0, 0, 1]) if abs(normal[2]) < 0.9 else np.array([1.0, 0, 0])
    right = np.cross(up, normal)
    right /= np.linalg.norm(right)
    up = np.cross(normal, right)
    return np.array([normal * dist + right * x * size + up * y * size for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))])


def hull(planes, size):
    """The faces of the space behind all planes: [(polygon, index of its plane)]"""
    faces = []
    for i, (n, d) in enumerate(planes):
        poly = sheet(n, d, size)
        for j, (m, e) in enumerate(planes):
            if i == j:
                continue
            if abs(n @ m - 1) < 1e-6 and abs(d - e) < 0.01:
                if j < i:
                    poly = None     # the same plane twice
                    break
                continue
            poly = cut(poly, m, e, 0.001)[1]
            if poly is None:
                break
        if poly is not None and area(poly) > 0.05:
            faces.append((poly, i))
    return faces


def split(faces, normal, dist):
    """A convex body, [(polygon, normal, dist)] looking outwards, in front of and behind a plane. None: nothing there"""
    epsilon = 0.02
    side = [f[0] @ normal - dist for f in faces]
    if min(s.min() for s in side) >= -epsilon:
        return faces, None
    if max(s.max() for s in side) <= epsilon:
        return None, faces
    front, back, rim = [], [], []
    for (poly, n, d), s in zip(faces, side):
        if s.max() <= epsilon:
            back.append((poly, n, d))
        elif s.min() >= -epsilon:
            front.append((poly, n, d))
        else:
            f, b = cut(poly, normal, dist, epsilon / 4)
            if f is not None:
                front.append((f, n, d))
            if b is not None:
                back.append((b, n, d))
        for part in (front[-1:] if s.max() > epsilon else []) + (back[-1:] if s.min() < -epsilon else []):
            rim += [p for p in part[0] if abs(p @ normal - dist) < epsilon * 2]
    if len(rim) > 2:
        rim = np.array(rim)
        middle = rim.mean(axis=0)
        u = np.cross(normal, (1, 0, 0) if abs(normal[0]) < 0.8 else (0, 1, 0))
        u /= np.linalg.norm(u)
        v = np.cross(normal, u)
        rim = rim[np.argsort(np.arctan2((rim - middle) @ v, (rim - middle) @ u))]
        rim = rim[np.linalg.norm(rim - np.roll(rim, 1, axis=0), axis=1) > 0.01]
        if len(rim) > 2:
            front.append((rim[::-1], -normal, -dist))
            back.append((rim, normal, dist))
    return front if len(front) > 3 else None, back if len(back) > 3 else None


def reach(normal):
    """How far the player's box reaches in a direction."""
    return np.abs(normal) @ PLAYER


class Tree:
    """One of the trees of a map: what a place is made of."""

    def __init__(self, bsp, which, model=0):
        self.bsp = bsp
        nodes = bsp.nodes if which == 0 else bsp.clipnodes
        self.plane, self.children = nodes['plane'].tolist(), nodes['children'].tolist()
        self.head = int(bsp.models[model]['head'][which])
        self.leaf = (lambda c: int(bsp.leafs[-1 - c]['contents'])) if which == 0 else (lambda c: c)
        box = bsp.models[0]
        self.size = float(max(np.abs(box['mins']).max(), np.abs(box['maxs']).max())) + 256

    def contents(self, points):
        """Of many places at once."""
        points = np.asarray(points, float)
        out = np.full(len(points), EMPTY)
        stack = [(self.head, np.arange(len(points)))]
        while stack:
            node, which = stack.pop()
            if not len(which):
                continue
            if node < 0:
                out[which] = self.leaf(node)
                continue
            n, d = self.bsp.normals[self.plane[node]], self.bsp.dists[self.plane[node]]
            front = points[which] @ n >= d
            stack += [(self.children[node][0], which[front]), (self.children[node][1], which[~front])]
        return out

    def cells(self, wanted):
        """[(contents, planes)] of every part with these contents. The planes look outwards."""
        found = []
        box = [(np.array(n, float), self.size) for n in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))]
        stack = [(self.head, box)]
        while stack:
            node, planes = stack.pop()
            if node < 0:
                contents = self.leaf(node)
                if contents in wanted:
                    found.append((contents, planes))
                continue
            n, d = self.bsp.normals[self.plane[node]], self.bsp.dists[self.plane[node]]
            stack += [(self.children[node][0], planes + [(-n, -d)]), (self.children[node][1], planes + [(n, d)])]
        return found

    def behind(self, poly, normal):
        """What is on the other side of a polygon that looks there: [(part of it, contents)]"""
        found, stack = [], [(self.head, poly)]
        while stack:
            node, p = stack.pop()
            if node < 0:
                found.append((p, self.leaf(node)))
                continue
            n, d = self.bsp.normals[self.plane[node]], self.bsp.dists[self.plane[node]]
            side = p @ n - d
            if np.abs(side).max() < 0.05:       # on the plane
                stack.append((self.children[node][0 if normal @ n > 0 else 1], p))
                continue
            for child, part in zip(self.children[node], cut(p, n, d)):
                if part is not None and area(part) > 0.01:
                    stack.append((child, part))
        return found


# --- writing ----------------------------------------------------------------------------------------

class Glb:
    def __init__(self):
        self.json = {'asset': {'version': '2.0', 'generator': 'They Hunger Redux bsp-to-glb'}, 'scene': 0, 'scenes': [{'name': 'map', 'nodes': []}],
                     'nodes': [], 'meshes': [], 'materials': [], 'textures': [], 'images': [], 'samplers': [{'wrapS': 10497, 'wrapT': 10497}],
                     'accessors': [], 'bufferViews': []}
        self.lights, self.bytes, self.materials, self.images, self.groups = [], bytearray(), {}, {}, {}
        self.shift = np.zeros(3)                # of the map that is written now
        self.models = 0                         # that the game will count, *1 and so on
        self.root = None                        # an object that everything written now belongs to

    def view(self, data):
        self.bytes += b'\0' * (-len(self.bytes) % 4)
        self.json['bufferViews'].append({'buffer': 0, 'byteOffset': len(self.bytes), 'byteLength': len(data)})
        self.bytes += data
        return len(self.json['bufferViews']) - 1

    def accessor(self, values, kind, component):
        a = {'bufferView': self.view(values.tobytes()), 'componentType': component, 'count': len(values), 'type': kind}
        if kind == 'VEC3':
            a.update(min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist())
        self.json['accessors'].append(a)
        return len(self.json['accessors']) - 1

    def image(self, png, kind='image/png'):
        if png not in self.images:
            self.json['images'].append({'mimeType': kind, 'bufferView': self.view(png)})
            self.json['textures'].append({'source': len(self.json['images']) - 1, 'sampler': 0})
            self.images[png] = len(self.json['textures']) - 1
        return self.images[png]

    def material(self, name, png=None, color=None, holes=False, **more):
        if name not in self.materials:
            pbr = {'metallicFactor': 0, 'roughnessFactor': 0.9}
            if png:
                pbr['baseColorTexture'] = {'index': self.image(png)}
            if color:
                pbr['baseColorFactor'] = color
            m = {'name': name, 'pbrMetallicRoughness': pbr, **more}
            if holes:
                m['alphaMode'] = 'MASK'
            elif color and color[3] < 1:
                m['alphaMode'] = 'BLEND'
            self.json['materials'].append(m)
            self.materials[name] = len(self.json['materials']) - 1
        return self.materials[name]

    def mesh(self, name, parts):
        """parts: {material: [(corners in game units, uv, triangles)]}"""
        primitives = []
        for material, polygons in parts.items():
            index, points, uvs, triangles = {}, [], [], []
            for corners, uv, tris in polygons:
                own = []
                for p, t in zip(corners, uv):
                    key = (*np.round(p, 3), *np.round(t, 5))
                    if key not in index:
                        index[key] = len(points)
                        points.append((p[1] * UNIT, p[2] * UNIT, p[0] * UNIT))
                        uvs.append(t)
                    own.append(index[key])
                triangles += [own[i] for i in tris]
            if not triangles:
                continue
            primitives.append({'attributes': {'POSITION': self.accessor(np.array(points, '<f4'), 'VEC3', 5126),
                                              'TEXCOORD_0': self.accessor(np.array(uvs, '<f4'), 'VEC2', 5126)},
                               'indices': self.accessor(np.array(triangles, '<u4'), 'SCALAR', 5125), 'material': material})
        if not primitives:
            return None
        self.json['meshes'].append({'name': name, 'primitives': primitives})
        return len(self.json['meshes']) - 1

    def node(self, group, name, at=(0, 0, 0), rotation=None, extras=None, **more):
        """Groups are only there to keep Blender's list of objects tidy."""
        if self.root:
            group = f'{group} of {self.root}'
        if group not in self.groups:
            self.json['nodes'].append({'name': group, 'children': []})
            self.groups[group] = len(self.json['nodes']) - 1
            above = self.json['nodes'][self.groups[self.root]]['children'] if self.root else self.json['scenes'][0]['nodes']
            above.append(self.groups[group])
        node = {'name': name, **more}
        at = np.asarray(at, float) + self.shift
        if any(at):
            node['translation'] = [at[1] * UNIT, at[2] * UNIT, at[0] * UNIT]
        if rotation:
            node['rotation'] = rotation
        if extras:
            node['extras'] = extras
        if 'mesh' in more and extras and 'classname' in extras:
            self.models += 1
        self.json['nodes'].append(node)
        self.json['nodes'][self.groups[group]]['children'].append(len(self.json['nodes']) - 1)

    def part(self, name, at):
        """From here on everything belongs to one object, which can be moved."""
        self.root, self.shift = name, np.zeros(3)
        self.json['nodes'].append({'name': name, 'children': [], 'translation': [at[1] * UNIT, at[2] * UNIT, at[0] * UNIT]})
        self.groups[name] = len(self.json['nodes']) - 1
        self.json['scenes'][0]['nodes'].append(self.groups[name])

    def light(self, name, kind, color, intensity, at, forward=None, cones=None, extras=None):
        light = {'name': name, 'type': kind, 'color': color, 'intensity': intensity}
        if cones:
            light['spot'] = {'innerConeAngle': min(cones[0], cones[1] * 0.999), 'outerConeAngle': cones[1]}
        self.lights.append(light)
        rotation = turned((0, 0, -1), forward) if forward is not None else None
        self.node('lights', name, at, rotation, extras, extensions={'KHR_lights_punctual': {'light': len(self.lights) - 1}})

    def write(self, path):
        if self.lights:
            self.json['extensionsUsed'] = ['KHR_lights_punctual']
            self.json['extensions'] = {'KHR_lights_punctual': {'lights': self.lights}}
        self.bytes += b'\0' * (-len(self.bytes) % 4)
        self.json['buffers'] = [{'byteLength': len(self.bytes)}]
        text = json.dumps({k: v for k, v in self.json.items() if v or k == 'scene'}, separators=(',', ':')).encode()
        text += b' ' * (-len(text) % 4)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(struct.pack('<4sII', b'glTF', 2, 28 + len(text) + len(self.bytes)) + struct.pack('<II', len(text), 0x4E4F534A) + text
                         + struct.pack('<II', len(self.bytes), 0x004E4942) + self.bytes)


def turned(own, forward):
    """The rotation (glTF) that makes this axis of an object look forward (game), with its top up."""
    f = np.array([forward[1], forward[2], forward[0]], float)
    f /= np.linalg.norm(f)
    up = np.array([0.0, 1, 0]) if abs(f[1]) < 0.9999 else np.array([0.0, 0, 1])
    z = f * own[2]                              # own is the Z axis, one way or the other
    x = np.cross(up, z)
    x /= np.linalg.norm(x)
    m = np.column_stack([x, np.cross(z, x), z])
    w = math.sqrt(max(0, 1 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    q = [math.copysign(math.sqrt(max(0, 1 + a)) / 2, b) for a, b in ((m[0, 0] - m[1, 1] - m[2, 2], m[2, 1] - m[1, 2]),
         (m[1, 1] - m[0, 0] - m[2, 2], m[0, 2] - m[2, 0]), (m[2, 2] - m[0, 0] - m[1, 1], m[1, 0] - m[0, 1]))]
    if w < 1e-4:                                # half a turn: the signs come from the axis itself
        values, vectors = np.linalg.eigh(m + m.T)
        q = vectors[:, -1].tolist()
    return [float(v) for v in (*q, w)]


def direction(pitch, yaw):
    p, y = math.radians(pitch), math.radians(yaw)
    return (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), -math.sin(p))


# --- the map ----------------------------------------------------------------------------------------

class Converter:
    def __init__(self, game, map_name, wads, glb=None):
        self.game, self.map, self.wads = game, map_name, wads
        self.bsp, self.glb = Bsp(game / f'HungerRedux/maps/{map_name}.bsp'), glb or Glb()
        # as a part of a joined map
        self.offset, self.seams, self.parts = np.zeros(3), [], [self]       # seams: (seam, which side is this map, the other maps there)
        self.names, self.styles, self.left_out, self.entries, self.more = {}, {}, set(), [], {}
        self.apart = None                       # where the map is when it is not joined yet
        self.notes, self.missing = Counter(), set()
        self.tree = Tree(self.bsp, 0)
        self.waits = any(dict(e).get('classname') == 'trigger_auto' for e in self.bsp.entities)
        self.others, self.numbers = {}, {}      # numbers: what a brush model of the .bsp became
        plants = game / f'rt/scenes/{map_name}/{map_name}.vegetation.json'
        self.planted = {m['model'] for m in json.loads(plants.read_text(encoding='utf-8')).get('movers', [])} if plants.exists() else set()

    # places, in the numbers of this map
    def own(self, points):
        """Which of these places come from this map?"""
        points = np.asarray(points, float).reshape(-1, 3) + self.offset
        mine = np.ones(len(points), bool)
        for seam, side in self.seams:
            mine &= seam.grid.look(seam.owner, points, side) == side
        return mine

    def is_open(self, points):
        contents = self.tree.contents(points)
        return (contents != SOLID) & (contents != SKY)

    def walking(self):
        """For join_maps.walked: does a player fit there, and where is somebody?"""
        big = Tree(self.bsp, 1)
        somebody = ('info_node', 'monster_', 'info_player_start', 'item_', 'weapon_', 'ammo_', 'info_landmark')
        seeds = [numbers(e['origin'])[:3] for e in map(dict, self.bsp.entities) if e.get('classname', '').startswith(somebody) and len(numbers(e.get('origin'))) == 3]
        return lambda p: (big.contents(p - self.offset) != SOLID) & self.own(p - self.offset), np.array(seeds).reshape(-1, 3) + self.offset

    def cut_up(self, poly, normal):
        """The parts of a polygon that come from this map."""
        if not self.seams:
            return [poly]
        found, stack = [], [poly]
        while stack:
            p = stack.pop()
            mine = self.own(samples(p, normal, 8.0) + normal * 2)
            if mine.all():
                found.append(p)
            elif mine.any():
                q = p + self.offset
                low, high = q.min(axis=0), q.max(axis=0)
                lines = [(high[a] - low[a], a, x) for a in range(3)
                         for x in [round((low[a] + high[a]) / 2 / join_maps.SIZE) * join_maps.SIZE] if low[a] + 0.1 < x < high[a] - 0.1]
                if not lines:
                    if self.own([p.mean(axis=0) + normal * 2])[0]:
                        found.append(p)
                    continue
                _, axis, x = max(lines)
                n = np.zeros(3)
                n[axis] = 1
                stack += [part for part in cut(p, n, x - self.offset[axis]) if part is not None]
        return found

    def seen_from_behind(self, poly, normal):
        """Where the maps are in each other's way, a wall can have the other map's open space behind it."""
        middle = poly.mean(axis=0)
        for other in self.parts:
            if other is not self:
                shift = self.offset - other.offset
                back, front = middle - normal * 4 + shift, middle + normal * 4 + shift
                if other.is_open([back, front]).all() and other.own([back])[0]:
                    return True
        return False

    # textures
    def material(self, texture):
        name, _, _, stored = self.bsp.textures[texture]
        if name in self.glb.materials:
            return self.glb.materials[name]
        if name in INVISIBLE:
            return self.glb.material(name, color=[1, 0.4, 0, 0.3])
        if name == 'sky':
            return self.glb.material(name, color=[0.3, 0.5, 0.9, 1])
        stored = stored or self.wads.find(name)
        png = picture(*stored, name.startswith('{'))[2] if stored else None
        if not png:
            self.missing.add(name)
        return self.glb.material(name, png, None if png else [0.6, 0.6, 0.6, 1], name.startswith('{'))

    def tool(self, name):
        return self.glb.material(name, color={'clip': [0.8, 0.1, 0.9, 0.3]}.get(name, [1, 0.4, 0, 0.3]))

    def uv(self, points, info, texture=None):
        _, width, height, _ = self.bsp.textures[info['texture'] if texture is None else texture]
        s, t = info['s'].astype(float), info['t'].astype(float)
        uv = np.column_stack([(points @ s[:3] + s[3]) / width, (points @ t[:3] + t[3]) / height])
        return uv - np.floor(uv.min(axis=0))

    def surfaces(self, model, centre, liquids=True):
        """The faces of a model by material."""
        m, parts = self.bsp.models[model], defaultdict(list)
        for face in self.bsp.faces[m['first']:m['first'] + m['count']]:
            info = self.bsp.texinfo[face['info']]
            if not liquids and self.bsp.textures[info['texture']][0].startswith(('!', '*', 'laser', 'water')):
                continue
            poly = self.bsp.polygon(face)
            if len(poly) < 3:
                continue
            if model and self.bsp.textures[info['texture']][0].startswith(('!', '*', 'laser', 'water')):
                # water has a face for each side. Only with the outer ones it is a closed body that one can be in
                normal = self.bsp.normals[face['plane']] * (-1 if face['side'] else 1)
                inside = Tree(self.bsp, 0, model).contents([poly.mean(axis=0) + normal * 0.5, poly.mean(axis=0) - normal * 0.5])
                if inside[0] in LIQUID_SKIN and inside[1] not in LIQUID_SKIN:
                    self.notes['inner faces of water left out'] += 1
                    continue
            normal = self.bsp.normals[face['plane']] * (-1 if face['side'] else 1)
            for piece in self.cut_up(poly, normal) if model == 0 else [poly]:
                uv = self.uv(piece, info)
                # clockwise becomes counter-clockwise
                fan = [i for k in range(2, len(piece)) for i in (0, k, k - 1)]
                parts[self.material(info['texture'])].append((piece - centre, uv, fan))
                if model == 0 and self.seams and self.seen_from_behind(piece, normal):
                    parts[self.material(info['texture'])].append((piece - centre, uv, fan[::-1]))
                    self.notes['walls that got a back'] += 1
        return parts

    # water of the world: in a .bsp it is a kind of space, here an entity with a closed surface
    def liquids(self):
        cells = [(c, hull(planes, self.tree.size * 2)) for c, planes in self.tree.cells(set(LIQUID_SKIN))]
        cells = [(c, faces) for c, faces in cells if len(faces) > 3]
        if not cells:
            return
        world, turbulent = self.bsp.models[0], []
        for face in self.bsp.faces[world['first']:world['first'] + world['count']]:
            info = self.bsp.texinfo[face['info']]
            if self.bsp.textures[info['texture']][0].startswith(('!', '*', 'laser', 'water')):
                turbulent.append((self.bsp.normals[face['plane']], self.bsp.dists[face['plane']], self.bsp.polygon(face), info))
        if not turbulent:
            self.notes['liquids without a texture'] += 1
            return
        # cells that touch are one body
        boxes = [(np.min([f.min(axis=0) for f, _ in faces], axis=0), np.max([f.max(axis=0) for f, _ in faces], axis=0)) for _, faces in cells]
        body = list(range(len(cells)))

        def root(i):
            while body[i] != i:
                i = body[i]
            return i
        for i in range(len(cells)):
            for j in range(i):
                if cells[i][0] == cells[j][0] and (boxes[i][0] <= boxes[j][1] + 0.1).all() and (boxes[j][0] <= boxes[i][1] + 0.1).all():
                    body[root(i)] = root(j)
        bodies = defaultdict(list)
        for i in range(len(cells)):
            bodies[root(i)].append(i)
        hidden = self.tool('trigger')
        for number, members in enumerate(bodies.values()):
            if self.seams:                      # a body is closed: it comes from the map that has more of it
                points = np.array([f.mean(axis=0) for i in members for f, _ in cells[i][1]])
                if self.own(points).mean() < 0.5:
                    continue
            parts, contents = defaultdict(list), cells[members[0]][0]
            low, high = np.min([boxes[i][0] for i in members], axis=0), np.max([boxes[i][1] for i in members], axis=0)
            centre = np.round((low + high) / 2)
            seen = False
            for i in members:
                for poly, _ in cells[i][1]:
                    normal = np.cross(poly[1] - poly[0], poly[2] - poly[0])
                    normal /= np.linalg.norm(normal)
                    for part, other in self.tree.behind(poly, normal):
                        if other in LIQUID_SKIN:
                            continue
                        fan = [k for n in range(2, len(part)) for k in (0, n - 1, n)]
                        if other == SOLID:
                            parts[hidden].append((part - centre, np.zeros((len(part), 2)), fan))
                            continue
                        middle = part.mean(axis=0)
                        same = [t for t in turbulent if abs(abs(t[0] @ normal) - 1) < 0.001 and abs(t[0] @ middle - t[1]) < 0.5]
                        info = min(same or turbulent, key=lambda t: np.linalg.norm(t[2].mean(axis=0) - middle))[3]
                        parts[self.material(info['texture'])].append((part - centre, self.uv(part, info), fan))
                        seen = True
            if not seen:
                continue                        # water behind walls
            keys = {'classname': 'func_water', 'skin': str(LIQUID_SKIN[contents])}
            self.glb.node('water', f'water {number + 1}', centre, extras=keys, mesh=self.glb.mesh(f'water {number + 1}', parts))
            self.notes['bodies of water'] += 1

    # invisible walls for players: they are only in the tree for things of that size
    def clips(self):
        """The tree has every wall grown by the size of the player. So: what is left of its walls when everything open grows by
        that size, without what can be seen in the map."""
        big, size = Tree(self.bsp, 1), self.tree.size
        # a box that is far too big everywhere is cut down along the tree
        solid, opened = [], []

        def descend(node, faces):
            if faces is None:
                return
            if node < 0:
                (solid if big.leaf(node) == SOLID else opened).append(faces)
                return
            n, d = self.bsp.normals[big.plane[node]], self.bsp.dists[big.plane[node]]
            front, back = split(faces, n, d)
            descend(big.children[node][0], front)
            descend(big.children[node][1], back)
        box = [(np.array(n, float), size) for n in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))]
        limit = sys.getrecursionlimit()
        sys.setrecursionlimit(20000)
        descend(big.head, [(p, box[i][0], box[i][1]) for p, i in hull(box, size * 2)])
        sys.setrecursionlimit(limit)

        bounds = lambda faces: (np.min([f[0].min(axis=0) for f in faces], axis=0), np.max([f[0].max(axis=0) for f in faces], axis=0))
        grown = []                              # the open parts, larger by the player
        for faces in opened:
            low, high = bounds(faces)
            planes = [(n, d + reach(n)) for _, n, d in faces]
            for axis in range(3):
                for sign, edge in ((1, high[axis]), (-1, -low[axis])):
                    n = np.zeros(3)
                    n[axis] = sign
                    planes.append((n, edge + PLAYER[axis]))
            grown.append(planes)
        if not grown:
            return
        lows = np.array([-np.array([p[1] for p in g[-5::2]]) for g in grown])
        highs = np.array([[p[1] for p in g[-6::2]] for g in grown])

        rng = np.random.default_rng(1)
        lattice = np.array([(x, y, z) for x in (-15.5, 0, 15.5) for y in (-15.5, 0, 15.5) for z in (-35.5, -18, 0, 18, 35.5)])
        pieces = []
        for faces in solid:
            # is there anything to see that explains it?
            corners = np.concatenate([f[0] for f in faces])
            weight = rng.exponential(size=(200, len(corners))) ** 3
            p = (weight / weight.sum(axis=1, keepdims=True)) @ corners
            p = p[self.tree.contents(p) != SOLID]
            free = np.ones(len(p), bool)
            for o in lattice:
                free[free] = self.tree.contents(p[free] + o) != SOLID
            if free.sum() < 2:
                continue
            low, high = bounds(faces)
            rest = [faces]
            near = np.nonzero((lows < high - 0.05).all(axis=1) & (highs > low + 0.05).all(axis=1))[0]
            for i in near[np.argsort(-np.prod(np.minimum(highs[near], high) - np.maximum(lows[near], low), axis=1))]:
                kept = []
                for body in rest:
                    if any(min((f[0] @ n).min() for f in body) >= d - 0.02 for n, d in grown[i]):
                        kept.append(body)       # out of its reach
                        continue
                    for n, d in grown[i]:
                        front, body = split(body, n, d)
                        if front:
                            kept.append(front)
                        if body is None:
                            break
                rest = kept
                if not rest:
                    break
            pieces += rest
        # only where the map is open
        shown = []

        def visible(node, faces):
            if faces is None:
                return
            if node < 0:
                if self.tree.leaf(node) != SOLID:
                    low, high = bounds(faces)
                    if (high - low).min() > 0.25:
                        shown.append(faces)
                return
            n, d = self.bsp.normals[self.tree.plane[node]], self.bsp.dists[self.tree.plane[node]]
            front, back = split(faces, n, d)
            visible(self.tree.children[node][0], front)
            visible(self.tree.children[node][1], back)
        for faces in pieces:
            visible(self.tree.head, faces)
        if not shown:
            return
        # faces between two pieces, or against a wall, are of no use
        planes = [(np.array([f[1] for f in faces]), np.array([f[2] for f in faces])) for faces in shown]
        lows, highs = (np.array(b) for b in zip(*(bounds(faces) for faces in shown)))
        parts = []
        for index, faces in enumerate(shown):
            for poly, n, _ in faces:
                if area(poly) < 0.5:
                    continue
                middle = poly.mean(axis=0)
                probe = np.concatenate([[middle], middle + (poly - middle) * 0.9]) + n * 0.1
                hidden = self.tree.contents(probe) == SOLID
                for i in np.nonzero((lows < probe.max(axis=0)).all(axis=1) & (highs > probe.min(axis=0)).all(axis=1))[0]:
                    if i != index:
                        hidden |= (probe @ planes[i][0].T <= planes[i][1] + 0.05).all(axis=1)
                if not hidden.all():
                    if np.cross(poly[1] - poly[0], poly[2] - poly[0]) @ n < 0:
                        poly = poly[::-1]
                    for piece in self.cut_up(poly, n):
                        parts.append((piece, np.zeros((len(piece), 2)), [k for j in range(2, len(piece)) for k in (0, j - 1, j)]))
        if parts:
            self.glb.node('world', 'invisible walls', mesh=self.glb.mesh('invisible walls', {self.tool('clip'): parts}))
            self.notes['invisible walls'] = len(shown)

    # entities
    def layout(self):
        """pickups/<map>.txt: ({skill: {model: item}}, items to add, corpses) or None"""
        path = self.game / f'HungerRedux/pickups/{self.map}.txt'
        if not path.exists():
            return None
        crates, items, corpses = {'easy': {}, 'normal': {}}, [], []
        for line in path.read_text(encoding='latin1').splitlines():
            word = line.split('//')[0].split()
            if len(word) < 4:
                continue
            skill, what = word[0].lower(), word[1]
            if what == 'crate':
                for s in crates:
                    if skill in ('all', s):
                        crates[s].setdefault(word[2], '' if word[3] == 'none' else word[3])
            elif what.startswith('corpse_'):
                corpses.append((skill, what, word[2:]))
            else:
                items.append((skill, what, [float(v) for v in word[2:5]], word[5:]))
        return crates, items, corpses

    def entity(self, keys, group=None):
        """keys: {key: text}. The place and direction go into the object where Blender can show them."""
        keys = dict(keys)
        name, model = keys.get('classname', ''), keys.pop('model', '')
        at = np.array((numbers(keys.pop('origin', '')) + [0, 0, 0])[:3])
        keys = self.renamed(keys)
        label = ' '.join(v for v in (name, keys.get('targetname', '')) if v)
        if re.fullmatch(r'\*\d+', model):
            number = int(model[1:])
            if model in self.planted and not name.startswith('trigger_'):
                keys['was'] = self.map + model      # the plants on it are known by that
            box = self.bsp.models[number]
            if not at.any() and name not in TURNING:
                at = np.round((box['mins'] + box['maxs']).astype(float) / 2)
                centre = at
            else:
                centre = np.zeros(3)
            mesh = self.glb.mesh(label, self.surfaces(number, centre))
            if mesh is None:
                self.notes['brush entities without a surface'] += 1
                return
            group = 'triggers' if name.startswith('trigger_') else 'brush entities'
            self.glb.node(group, label, at, extras=keys, mesh=mesh)
            if name != 'trigger_weather':
                self.numbers[model] = f'*{self.glb.models}'
            return
        if model:
            keys['model'] = model
        angles = numbers(keys.get('angles')) if 'angles' in keys else None
        if 'angle' in keys and angles is None and (numbers(keys['angle']) or [-1])[0] >= 0:
            angles = [0, numbers(keys['angle'])[0], 0]
        rotation = None
        if angles is not None and len(angles) == 3 and abs(angles[0]) < 89 and not angles[2]:
            keys.pop('angles', None)
            keys.pop('angle', None)
            if angles[0] or angles[1] % 360:
                rotation = turned((0, 0, 1), direction(angles[0], angles[1]))
        self.glb.node(group or ('monsters' if name.startswith('monster') else 'paths' if name.startswith(('path_', 'info_node')) else
                                'items' if name.startswith(('item_', 'weapon_', 'ammo_')) else 'sounds' if name in ('ambient_generic', 'env_sound') else
                                'entities'), label, at, rotation, keys)

    def entities(self, has_lights):
        layout = self.layout()
        fixes = self.game / f'HungerRedux/mapfixes/{self.map}.txt'
        removed, added = set(), []
        for line in fixes.read_text(encoding='latin1').splitlines() if fixes.exists() else ():
            word = line.split('//')[0].split()
            if len(word) == 3 and word[0] == 'remove':
                removed.add((word[1], word[2].lower()))
            elif len(word) > 1 and word[0] == 'spawn':
                added.append({'classname': word[1], **{k: v.replace(',', ' ') for k, v in (w.split('=', 1) for w in word[2:] if '=' in w)}})
        corpses = layout[2] if layout else []

        for index, pairs in enumerate(self.bsp.entities):
            keys = {}
            for k, v in pairs:
                if v != '' and k != '':
                    keys[k] = v
            name = keys.get('classname', '')
            if index in self.left_out:
                if name == 'trigger_changelevel':
                    self.weather(keys)
                continue
            if name == 'trigger_auto' and self.entries:
                # it happens when the player comes in, not when the joined map starts
                keys.update(classname='trigger_relay', targetname=f'enter {self.map}', spawnflags='1')
                if 'globalstate' in keys:
                    self.notes['trigger_auto that no longer look at their globalstate'] += 1
                self.notes['trigger_auto that wait for the player to come in'] += 1
            if name == 'worldspawn' and self is not self.parts[0]:
                continue
            if name == 'worldspawn':
                # an object, not the properties of the scene: Blender replaces those when another map is imported
                self.glb.node('entities', f'settings of {self.map}', extras={
                    'classname': 'worldspawn', 'converted': self.map, 'looklike': self.map,
                    **{k: v for k, v in keys.items() if k not in ('classname', 'wad', 'mapversion', '_generator', '_editor', 'CRC', 'MaxRange', 'origin', 'light')}})
                continue
            if any(keys.get(k, '').lower() == v for k, v in removed):
                self.notes['removed by mapfixes'] += 1
                continue
            if layout and (name.startswith(('weapon_', 'ammo_')) or name in LAYOUT_ITEMS):
                self.notes['old pickups left out'] += 1
                continue
            if name in ('light', 'light_spot', 'light_environment'):
                # what is seen comes from the scene file, but switches need the entity
                if not has_lights:
                    self.old_light(keys)
                    continue
                if 'targetname' not in keys:
                    continue
                keys = {k: v for k, v in keys.items() if not k.startswith('_') and k not in ('pitch', 'angle', 'angles')}
                keys['classname'] = 'light'
                if 'style' in keys:
                    keys['style'] = str(self.style(keys['style']))
                self.entity(keys, 'light switches')
                continue
            if layout and re.fullmatch(r'\*\d+', keys.get('model', '')) and name in ('func_breakable', 'func_pushable'):
                keys.pop('spawnobject', None)
                normal, easy = (layout[0][s].get(keys['model'], '') for s in ('normal', 'easy'))
                if normal:
                    keys['loot'] = normal
                if easy != normal:
                    keys['loot_easy'] = easy or 'none'
            spot, gone = numbers(keys.get('origin')), False
            for skill, what, word in corpses:
                if len(spot) == 3 and what != 'corpse_add' and np.linalg.norm(np.array([float(v) for v in word[:3]]) - spot) < 4 \
                        and name.endswith('_dead'):
                    if skill != 'all':
                        self.notes['corpses for one skill only, taken for all'] += 1
                    if what == 'corpse_del':
                        gone = True
                    else:
                        keys.update(origin=' '.join(word[3:6]), angles=f'0 {word[6]} 0')
                        keys.pop('angle', None)
            if not gone:
                self.entity(keys)
                if name == 'trigger_changelevel':
                    self.weather(keys)

        for skill, name, at, more in layout[1] if layout else ():
            keys = {'classname': name, 'origin': '%g %g %g' % tuple(at)}
            for i, word in enumerate(more):
                if '=' in word:
                    k, v = word.split('=', 1)
                    keys[k] = v
                elif i == 0:
                    keys['angles'] = f'0 {word} 0'
            if skill != 'all':
                keys['skill'] = skill
            self.entity(keys)
            self.notes['items of the pickup layout'] += 1
        for skill, what, word in corpses:
            if what == 'corpse_add':
                keys = {'classname': word[0], 'origin': ' '.join(word[1:4])}
                for w in word[4:]:
                    if w.startswith('pose='):
                        keys['pose'] = w[5:]
                    else:
                        keys['angles'] = f'0 {w} 0'
                if skill != 'all':
                    keys['skill'] = skill
                self.entity(keys)
        for keys in [*added, *self.more.values()]:
            self.entity(keys)
        for part, model in self.entries if self.waits else ():
            part.entity({'classname': 'trigger_once', 'model': model, 'target': f'enter {self.map}'})

    # weather
    def around(self, keys):
        """The planes and textures of the walls at a level change, seen from its landmark."""
        spot = [numbers(k.get('origin')) for k in map(dict, self.bsp.entities)
                if k.get('classname') == 'info_landmark' and k.get('targetname', '').lower() == keys['landmark'].lower()]
        if not spot or len(spot[0]) != 3:
            return None, None
        box = self.bsp.models[int(keys['model'][1:])]
        return np.array(spot[0]), (box['mins'] - 96.0 - spot[0], box['maxs'] + 96.0 - spot[0])

    def world_polygons(self):
        """[(corners, normal, texture)]"""
        if not hasattr(self, 'polygons'):
            world = self.bsp.models[0]
            self.polygons = [(self.bsp.polygon(f), self.bsp.normals[f['plane']] * (-1 if f['side'] else 1), int(self.bsp.texinfo[f['info']]['texture']))
                             for f in self.bsp.faces[world['first']:world['first'] + world['count']]]
        return self.polygons

    def walls(self, spot, box):
        found = set()
        for poly, n, texture in self.world_polygons():
            if (poly.min(axis=0) <= box[1] + spot).all() and (poly.max(axis=0) >= box[0] + spot).all():
                found.add((*(np.round(n, 2) + 0.0), round(float((poly[0] - spot) @ n)), self.bsp.textures[texture][0]))
        return found

    def leads_on(self, keys):
        """Is the other side of a level change the same place? Then the maps can be joined there. If not, it's a jump: the next
        episode, a ride. The map it leads to, or None"""
        name = keys.get('map', '').lower()
        if not keys.get('landmark') or not re.fullmatch(r'\*\d+', keys.get('model', '')) or not (self.game / f'HungerRedux/maps/{name}.bsp').exists():
            return None
        if name not in self.others:
            self.others[name] = Converter(self.game, name, self.wads)
        other = self.others[name]

        def alike(a, b, keys):
            spot, box = a.around(keys)
            there, _ = b.around({**keys, 'model': '*0'})
            if spot is None or there is None:
                return False
            mine, its = a.walls(spot, box), b.walls(there, box)
            same = len(mine & its)
            return same >= 2 and same >= 0.4 * min(len(mine), len(its))
        if not alike(self, other, keys):
            return None
        for back in map(dict, other.bsp.entities):
            if back.get('classname') == 'trigger_changelevel' and back.get('map', '').lower() == self.map.lower() \
                    and back.get('landmark', '').lower() == keys['landmark'].lower() and not alike(other, self, back):
                return None
        return other

    def weather(self, keys):
        other = self.leads_on(keys)
        if not other:
            self.notes['level changes that jump'] += 1
            return
        sky = next((k.get('skyname', '') for k in map(dict, other.bsp.entities) if k.get('classname') == 'worldspawn'), '')
        self.entity({'classname': 'trigger_weather', 'model': keys['model'], 'weather': other.map, 'fade': '12', **({'skyname': sky} if sky else {})})
        self.notes['weather triggers'] += 1

    def frames(self):
        """Textures like +0button and -1floor belong to a series. Without the others the game can't show it."""
        used, wanted = set(self.glb.materials), []
        for index, (name, *_, stored) in enumerate(self.bsp.textures):
            if name[:1] in '+-' and name and name not in used and any(u[:1] == name[0] and u[2:] == name[2:] for u in used):
                wanted.append(index)
        if not wanted:
            return
        parts = {}
        for i, index in enumerate(wanted):
            corners = np.array([(0, i * 40.0, 0), (0, i * 40.0 + 32, 0), (0, i * 40.0 + 32, 32), (0, i * 40.0, 32)])
            parts[self.material(index)] = [(corners, np.array([(0, 1), (1, 1), (1, 0), (0, 0)], float), [0, 1, 2, 0, 2, 3])]
        box = self.bsp.models[0]
        at = np.array([box['mins'][0], box['mins'][1], box['maxs'][2] + 64], float)
        # the game removes an info_null at once, but knows its textures then
        self.glb.node('entities', 'texture frames', at, extras={'classname': 'info_null'}, mesh=self.glb.mesh('texture frames', parts))

    def plants(self):
        """Trees and forest edges come from the files of the original, wherever this object is moved to."""
        folder = self.game / f'rt/scenes/{self.map}'
        if any((folder / f'{self.map}.{kind}.json').exists() for kind in ('vegetation', 'trees')):
            self.glb.node('entities', f'plants of {self.map}', extras={'classname': 'info_plants', 'map': self.map})

    # lights
    def scene(self):
        """The scene file of the renderer: lights in its own numbers, and objects that were added to the map."""
        path = self.game / f'rt/scenes/{self.map}/{self.map}.gltf'
        if not path.exists():
            return False
        g = json.loads(path.read_text(encoding='utf-8'))
        nodes = g.get('nodes', [])
        root = next((n for n in nodes if n.get('name') == 'rtgl1_main_root'), None)
        children = [nodes[c] for c in root.get('children', [])] if root else []
        found, extras = [], g.get('extras', {})
        if extras.get('rt_suppress_original_lights'):
            for l in extras.get('rt_editor_lights', []):
                found.append((l['name'], l['type'], [c / 255 for c in l['color']], l['intensity'], l['position'], l['direction'],
                              (l['innerConeAngle'], l['outerConeAngle']), l))
        else:
            lights = g.get('extensions', {}).get('KHR_lights_punctual', {}).get('lights', [])
            for n in children:
                index = n.get('extensions', {}).get('KHR_lights_punctual', {}).get('light')
                if index is None:
                    continue
                l, m = lights[index], matrix(n)
                spot = l.get('spot', {})
                found.append((n.get('name', 'light'), l['type'], l.get('color', [1, 1, 1]), l.get('intensity', 1) * (1 if l['type'] == 'directional' else 4 * math.pi),
                              m[:3, 3], -m[:3, 2], (spot.get('innerConeAngle', 0), spot.get('outerConeAngle', math.pi / 4)),
                              {**l.get('extras', {})}))
        sun = False
        for name, kind, color, intensity, at, forward, cones, more in found:
            if kind == 'directional':
                if sun or self is not self.parts[0]:
                    continue
                sun = True
                self.glb.light(name, kind, color, intensity / SUN, (0, 0, 0), forward, extras={'_volumetric': 1} if more.get('isVolumetric') else None)
                continue
            if self.seams and not self.own([at])[0]:
                continue
            keys = {'_radius': round(float(more.get('rt_source_radius', 2)), 3)}
            if more.get('lightstyle'):
                keys['style'] = self.style(more['lightstyle'])
            if more.get('isVolumetric'):
                keys['_volumetric'] = 1
            fill = more.get('ambient', 0) or (1 if self.floats(at) else -1)
            if fill > 0:
                keys['_fill'] = 1
            self.glb.light(name, kind, color, intensity / SCENE_LAMP, at, forward if kind == 'spot' else None, cones if kind == 'spot' else None, keys)
        for n in children:
            if 'mesh' in n and not n.get('name', '').startswith(('maps/', '*')):
                self.scene_mesh(path.parent, g, n)
        self.notes['lights'] = len(found)
        return bool(found)

    def floats(self, at):
        """The renderer takes a light that is far from any surface for one that only brightens the map."""
        if not hasattr(self, 'triangles'):
            box = self.bsp.models[0]
            rows = []
            for face in self.bsp.faces[box['first']:box['first'] + box['count']]:
                p = self.bsp.polygon(face)
                rows += [(p[0], p[i - 1], p[i]) for i in range(2, len(p))]
            self.triangles = np.array(rows)
        return distance(np.array(at, float), self.triangles) > 40

    def old_light(self, keys):
        value = numbers(keys.get('_light')) + [255] * 4
        if len(numbers(keys.get('_light'))) < 3:
            value = [value[0]] * 3 + [255]
        kind = {'light': 'point', 'light_spot': 'spot', 'light_environment': 'directional'}[keys['classname']]
        place = (numbers(keys.get('origin')) + [0, 0, 0])[:3]
        if self.seams and not (self.own([place])[0] if kind != 'directional' else self is self.parts[0]):
            return
        extras = self.renamed({k: v for k, v in keys.items() if k in ('targetname', 'style', '_fade', 'pattern', 'spawnflags')})
        if 'style' in extras:
            extras['style'] = str(self.style(extras['style']))
        angles = numbers(keys.get('angles')) + [0, 0, 0]
        pitch, yaw = -float(keys.get('pitch', -angles[0])), float(keys.get('angle', angles[1]))
        self.glb.light(' '.join(v for v in (keys['classname'], keys.get('targetname', '')) if v), kind, [min(c / 255, 1) for c in value[:3]],
                       value[3] / 255 * (7000 / SUN if kind == 'directional' else 1000 / LAMP), (numbers(keys.get('origin')) + [0, 0, 0])[:3],
                       None if kind == 'point' else direction(pitch, yaw),
                       (math.radians(float(keys.get('_cone', 30))), math.radians(float(keys.get('_cone2', keys.get('_cone', 45))))) if kind == 'spot' else None,
                       extras)

    def scene_mesh(self, folder, g, node):
        """An object somebody added to the scene file. It is only seen, as before."""
        def read(index):
            a = g['accessors'][index]
            v = g['bufferViews'][a['bufferView']]
            kind = {5121: '<u1', 5123: '<u2', 5125: '<u4', 5126: '<f4'}[a['componentType']]
            width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
            data = (folder / g['buffers'][v['buffer']]['uri']).read_bytes()
            at, stride = v.get('byteOffset', 0) + a.get('byteOffset', 0), v.get('byteStride', width * int(kind[2]))
            rows = np.lib.stride_tricks.as_strided(np.frombuffer(data, np.uint8)[at:], (a['count'], width * int(kind[2])), (stride, 1))
            return np.frombuffer(rows.tobytes(), kind).reshape(a['count'], width)
        m, parts = matrix(node), defaultdict(list)
        middle = None
        for p in g['meshes'][node['mesh']]['primitives']:
            points = read(p['attributes']['POSITION']).astype(float) @ m[:3, :3].T + m[:3, 3]
            middle = np.round(points.mean(axis=0)) if middle is None else middle
            uv = read(p['attributes']['TEXCOORD_0']).astype(float) if 'TEXCOORD_0' in p['attributes'] else np.zeros((len(points), 2))
            tris = read(p['indices']).ravel().tolist()
            if np.linalg.det(m[:3, :3]) < 0:
                tris = [i for k in range(0, len(tris), 3) for i in (tris[k], tris[k + 2], tris[k + 1])]
            source = g['materials'][p['material']] if 'material' in p else {'name': 'plain'}
            texture = source.get('pbrMetallicRoughness', {}).get('baseColorTexture')
            name, own = source.get('name', 'plain'), None
            if texture:
                uri = g['images'][g['textures'][texture['index']]['source']].get('uri', '')
                name, own = Path(uri).stem or name, folder / uri
            name = re.sub(r'^#?maps[/_\\]', '', name).split('.')[0].lower()
            if source.get('alphaMode') == 'MASK' and not name.startswith('{'):
                name = '{' + name               # that is how the game knows textures with holes
            stored = self.wads.find(name) or next((s for n, _, _, s in self.bsp.textures if n == name and s), None)
            png = picture(*stored)[2] if stored else None
            if not png and own and own.is_file():
                file = io.BytesIO()
                Image.open(own).save(file, 'PNG')
                png = file.getvalue()
            color = source.get('pbrMetallicRoughness', {}).get('baseColorFactor')
            more = {k: source[k] for k in ('emissiveFactor',) if k in source}
            material = self.glb.material(name[:15], png, None if png else color or [0.6, 0.6, 0.6, 1], name.startswith('{'), **more)
            parts[material].append((points - middle, uv, tris))
        if middle is not None and self.own([middle])[0]:
            self.glb.node('scene objects', node['name'], middle, extras={'solid': 0}, mesh=self.glb.mesh(node['name'], parts))
            self.notes['objects of the scene file'] += 1

    # names and light styles
    def style(self, number):
        number = int(float(number))
        return self.styles.get(number, number)

    def renamed(self, keys):
        """With the names that this map's entities have in the joined map."""
        if not self.names:
            return keys
        manager, out = keys.get('classname') == 'multi_manager', {}
        for k, v in keys.items():
            if manager and k.lower() not in MANAGER_KEYS:
                base, sign, count = k.partition('#')    # name#2: the same target a second time
                k = self.names.get(base.lower(), base) + sign + count
            elif isinstance(v, str) and k.lower() not in NOT_NAMES and v.lower() in self.names:
                v = self.names[v.lower()]
            out[k] = v
        return out

    def run(self):
        if self.apart is None:
            self.glb.shift = self.offset
        else:
            self.glb.part(self.map, self.apart)
        self.glb.node('world', self.map, mesh=self.glb.mesh(self.map, self.surfaces(0, np.zeros(3), liquids=False)))
        self.liquids()
        self.clips()
        self.entities(self.scene())
        self.frames()
        self.plants()
        return self.glb


def samples(poly, normal, step=16.0):
    """Points all over a polygon, one of them in its middle."""
    a = int(np.argmax(np.abs(normal)))
    axes = [i for i in range(3) if i != a]
    q = poly[:, axes]
    low, high = q.min(axis=0), q.max(axis=0)
    grid = np.stack(np.meshgrid(*(np.arange(math.floor(low[i] / step) * step + step / 2, high[i] + step, step) for i in (0, 1)), indexing='ij'), -1).reshape(-1, 2)
    grid = np.concatenate([grid[covers(q, grid)], [q.mean(axis=0)]])
    out = np.zeros((len(grid), 3))
    out[:, axes], out[:, a] = grid, (poly[0] @ normal - grid @ normal[axes]) / normal[a]
    return out


def covers(corners, points, margin=0.5):
    """Which points are in a flat convex polygon?"""
    edges = np.roll(corners, -1, axis=0) - corners
    side = edges[None, :, 0] * (points[:, None, 1] - corners[None, :, 1]) - edges[None, :, 1] * (points[:, None, 0] - corners[None, :, 0])
    margin = margin * np.linalg.norm(edges, axis=1)
    return (side >= -margin).all(axis=1) | (side <= margin).all(axis=1)


# --- several maps as one ----------------------------------------------------------------------------

class Joiner:
    """Puts maps together that are parts of one place."""

    def __init__(self, game, maps, wads, whole=False, apart=False):
        """whole: cut nothing. apart: put them next to each other, complete, each on an object of its own (tools/blender_map.py)"""
        self.whole, self.apart, self.gates = whole or apart, apart, []
        self.glb = Glb()
        self.parts = [Converter(game, m, wads, self.glb) for m in maps]
        self.warnings, self.names, self.used = [], set(), set()
        self.facts = {}

    def place(self):
        """Where each map goes: the landmarks of the level changes between them say it."""
        placed, left = [self.parts[0]], self.parts[1:]
        while left:
            for part in left:
                spots = []
                for other in placed:
                    for a, b in ((other, part), (part, other)):
                        for keys in map(dict, a.bsp.entities):
                            if keys.get('classname') != 'trigger_changelevel' or keys.get('map', '').lower() != b.map.lower() or not a.leads_on(keys):
                                continue
                            here, there = a.around(keys)[0], b.around({**keys, 'model': '*0'})[0]
                            spots.append((other.offset + here - there if a is other else other.offset + there - here))
                if spots:
                    choices = [np.array(c) for c, _ in Counter(tuple(np.round(p).tolist()) for p in spots).most_common()]
                    # two ways that don't agree about the place: the one with less trouble
                    part.offset = min(choices, key=lambda c: self.trouble(placed, part, c)) if len(choices) > 1 else choices[0]
                    placed.append(part)
                    left.remove(part)
                    break
            else:
                if self.apart:                  # somewhere, spread() finds a free place
                    placed.append(left.pop(0))
                    continue
                raise SystemExit(f'{", ".join(p.map for p in left)}: no level change shows the same place as in {", ".join(p.map for p in placed)}. '
                                 'Such maps are not next to each other.')
        self.parts = placed
        for part in placed:
            part.parts = placed

    def spread(self, gap=768):
        """Move the maps away from each other until none is over another. Each stays on its side as far as that goes."""
        boxes = [np.array([p.bsp.models[0]['mins'], p.bsp.models[0]['maxs']])[:, :2] + p.offset[:2] for p in self.parts]
        moved, tries = True, 0
        while moved and tries < 1000:
            moved, tries = False, tries + 1
            for i in range(1, len(boxes)):
                for k in range(i):
                    over = np.minimum(boxes[i][1], boxes[k][1]) - np.maximum(boxes[i][0], boxes[k][0]) + gap
                    if over.min() <= 0.5:
                        continue
                    axis = int(np.argmin(over))
                    way = 1 if boxes[i][:, axis].mean() >= boxes[k][:, axis].mean() else -1
                    boxes[i][:, axis] += way * over[axis]
                    moved = True
        for part, box in zip(self.parts, boxes):
            part.apart = np.array([*np.round((box[0] - part.bsp.models[0]['mins'][:2]) / 16) * 16, part.offset[2]])

    def differing(self, before, part, low, high):
        """Points in front of surfaces that only one side has."""
        lists = []
        for maps in (before, [part]):
            lists.append([(p + m.offset, n, m.bsp.textures[t][0], m) for m in maps for p, n, t in m.world_polygons()])
        key = lambda p, n, t: (*(np.round(n, 2) + 0.0).tolist(), round(float(p[0] @ n)), t)
        found = []
        for mine, other in (lists, lists[::-1]):
            same = defaultdict(list)
            for p, n, t, m in other:
                same[key(p, n, t)].append((p, m))
            for p, n, t, m in mine:
                if (p.max(axis=0) < low).any() or (p.min(axis=0) > high).any():
                    continue
                points = samples(p, n)
                points = points[m.own(points + n * 2 - m.offset)]
                if not len(points):
                    continue
                a = int(np.argmax(np.abs(n)))
                axes, there = [i for i in range(3) if i != a], np.zeros(len(points), bool)
                for q, k in same.get(key(p, n, t), ()):
                    there |= covers(q[:, axes], points[:, axes]) & k.own(points + n * 2 - k.offset)
                if not there.all():
                    found.append(points[~there] + n * 2)
        return np.concatenate(found) if found else np.zeros((0, 3))

    def trouble(self, placed, part, offset):
        part.offset = offset
        return sum(seam.bad for seam in (self.seam(other, part) for other in placed) if seam)

    def seam(self, other, part):
        low = np.maximum(part.bsp.models[0]['mins'] + part.offset, other.bsp.models[0]['mins'] + other.offset)
        high = np.minimum(part.bsp.models[0]['maxs'] + part.offset, other.bsp.models[0]['maxs'] + other.offset)
        if (high - low).min() <= 0:
            return None
        return join_maps.decide(low, high, lambda p: other.is_open(p - other.offset) & other.own(p - other.offset),
                                lambda p: part.is_open(p - part.offset) & part.own(p - part.offset), self.differing([other], part, low, high),
                                tuple(m.walking() for m in (other, part)))

    def seams(self):
        for i, part in enumerate(self.parts[1:], 1):
            for other in self.parts[:i]:        # one at a time: each pair has its own place where both are
                seam = self.seam(other, part)
                if not seam:
                    continue
                other.seams.append((seam, join_maps.FIRST))
                part.seams.append((seam, join_maps.SECOND))
                for count, a, b in seam.clashes[:5]:
                    if count >= 50:
                        self.warnings.append(f'{other.map} and {part.map} are in each other\'s way from {tuple(a)} to {tuple(b)}')

    def box(self, part, keys):
        """Where an entity is in the joined map: (middle, half its size)"""
        at = np.array((numbers(keys.get('origin')) + [0, 0, 0])[:3])
        if re.fullmatch(r'\*\d+', keys.get('model', '')):
            m = part.bsp.models[int(keys['model'][1:])]
            return at + (m['mins'].astype(float) + m['maxs']) / 2 + part.offset, (m['maxs'].astype(float) - m['mins']) / 2
        return at + part.offset, np.zeros(3)

    def entities(self):
        """What is there twice, what goes, and what needs another name."""
        kept = []                               # (part, index, keys, middle, half)
        gone = Counter()
        for number, part in enumerate(self.parts):
            twins, mine = {}, []
            for index, pairs in enumerate(part.bsp.entities):
                keys = {k: v for k, v in pairs if k and v}
                name = keys.get('classname', '')
                if name in ('worldspawn', ''):
                    continue
                middle, half = self.box(part, keys)
                if name == 'trigger_changelevel':
                    to = next((p for p in self.parts if p.map.lower() == keys.get('map', '').lower()), None)
                    if to and part.leads_on(keys):
                        here, there = part.around(keys)[0] + part.offset, to.around({**keys, 'model': '*0'})[0] + to.offset
                        if self.apart:
                            self.gates.append((keys['landmark'].lower(), part, to, middle - part.offset, here - part.offset))
                        if self.apart or np.abs(here - there).max() < 4:
                            part.left_out.add(index)
                            if self.parts.index(to) > number:
                                to.entries.append((part, keys['model']))
                            continue
                        # it is somewhere else in the joined map: the player is moved there, without loading
                        part.left_out.add(index)
                        to.entries.append((part, keys['model']))
                        mark = keys['landmark'].lower()
                        for p, spot in ((part, here), (to, there)):
                            p.more[f'{mark}_{p.map}'] = {'classname': 'info_target', 'targetname': f'{mark}_{p.map}', 'origin': '%g %g %g' % tuple(spot - p.offset)}
                        part.more[f'teleport {mark}'] = {'classname': 'trigger_teleport', 'model': keys['model'], 'target': f'{mark}_{to.map}', 'landmark': f'{mark}_{part.map}'}
                        self.warnings.append(f'the way from {part.map} to {to.map} at {mark} is a teleport: there the two don\'t fit together')
                        continue
                if name in ('info_player_start', 'info_player_coop') and number:
                    part.left_out.add(index)
                    continue
                # maps that are apart stay complete, whoever puts them together decides what goes
                twin = None if self.apart else next((k for k in kept if k[2]['classname'] == name and np.abs(k[3] - middle).max() < 4 and np.abs(k[4] - half).max() < 4
                             and k[2].get('target', '').lower() == keys.get('target', '').lower()), None)
                entry = (part, index, keys, middle, half)
                if twin:
                    twins[index] = twin
                    # the one goes whose place comes from the other map
                    loser = entry if not part.own([middle - part.offset])[0] or twin[0].own([middle - twin[0].offset])[0] else twin
                    loser[0].left_out.add(loser[1])
                    gone['twice'] += 1
                    if loser is entry:
                        continue
                    kept.remove(twin)
                mine.append(entry)
            self.rename(part, number, twins)
            kept += mine
        # things that stand where another map has something else
        for part, index, keys, middle, half in list(kept):
            name = keys['classname']
            if not part.seams or name.startswith(NOWHERE) or name == 'info_landmark':
                continue
            spread = np.array([(x, y, z) for x in (-0.8, 0, 0.8) for y in (-0.8, 0, 0.8) for z in (-0.8, 0, 0.8)]) if half.any() else np.zeros((1, 3))
            points = middle + spread * half
            if part.own(points - part.offset).mean() >= 0.5:
                continue
            others = [o for o in part.parts if o is not part]
            same = any(self.alike(part, o, middle) for o in others)
            blocked = half.any() and any(k[0] is not part and k[4].any() and k[2]['classname'].startswith('func_') and name.startswith('func_')
                                         and (np.minimum(k[3] + k[4], middle + half) - np.maximum(k[3] - k[4], middle - half) > 2).all() for k in kept)
            if same and not blocked:
                continue
            part.left_out.add(index)
            gone[f'{name} of {part.map}'] += 1
        # landmarks between the joined maps are of no use, and could be taken for others
        for part in self.parts:
            wanted = {dict(e).get('landmark', '').lower() for i, e in enumerate(part.bsp.entities)
                      if dict(e).get('classname') == 'trigger_changelevel' and i not in part.left_out}
            wanted |= self.arrivals(part)
            for index, keys in enumerate(map(dict, part.bsp.entities)):
                if keys.get('classname') == 'info_landmark' and keys.get('targetname', '').lower() not in wanted:
                    part.left_out.add(index)
        return gone

    def arrivals(self, part):
        """The landmarks of a map where one comes from maps that are not joined with it"""
        if not hasattr(self, 'ways'):
            self.ways = []
            for f in (part.game / 'HungerRedux/maps').glob('*.bsp'):
                data = f.read_bytes()
                at, size = struct.unpack_from('<ii', data, 4)
                for block in re.findall(r'\{[^}]*\}', data[at:at + size].decode('latin1')):
                    keys = dict(re.findall(r'"([^"]*)"\s*"([^"]*)"', block))
                    if keys.get('classname') == 'trigger_changelevel':
                        self.ways.append((f.stem.lower(), keys.get('map', '').lower(), keys.get('landmark', '').lower()))
        inside = {p.map.lower() for p in self.parts}
        return {mark for here, to, mark in self.ways if to == part.map.lower() and here not in inside and mark}

    def alike(self, part, other, place):
        """Is this place the same in both maps?"""
        for seam, _ in part.seams:
            if any(seam is s for s, _ in other.seams):
                return seam.grid.look(seam.same, [place], False)[0]
        return False

    def rename(self, part, number, twins):
        all_ = [{k: v for k, v in e if k and v} for e in part.bsp.entities]
        named = lambda e: [e[k] for k in ('targetname',) + (('netname',) if e.get('classname') == 'monstermaker' else ()) if k in e and e['classname'] != 'info_landmark']
        mine = {n.lower(): n for e in all_ for n in named(e)}
        shared = {twin[2]['targetname'].lower() for index, twin in twins.items()
                  if twin[2].get('targetname') and twin[2]['targetname'].lower() == all_[index].get('targetname', '').lower()}
        for low, name in mine.items():
            if low in self.names and low not in shared:
                part.names[low] = f'{name}_{part.map}'
        self.names |= {part.names.get(low, name).lower() for low, name in mine.items()}
        # a style for each group of lamps that is switched
        for index, twin in twins.items():
            a, b = all_[index].get('style'), twin[2].get('style')
            if all_[index].get('classname', '').startswith('light') and a and b and int(float(a)) >= 32:
                part.styles[int(float(a))] = twin[0].style(b)
        own = sorted({int(float(e['style'])) for e in all_ if e.get('classname', '').startswith('light') and int(float(e.get('style', 0))) >= 32})
        for style in own:
            if style not in part.styles:
                free = style if style not in self.used else next((n for n in range(32, 255) if n != 63 and n not in self.used and n not in own), None)
                if free is None:
                    raise SystemExit('More than 223 groups of lamps are switched in these maps. The game has no more light styles.')
                part.styles[style] = free
            self.used.add(part.styles[style])

    def nowhere(self):
        """A map often calls names that nobody has there. In the joined map a neighbour may have one: it must not hear that"""
        has = {}
        for part in self.parts:
            own = {e[k].lower() for e in ({k: v for k, v in e if k and v} for e in part.bsp.entities) for k in ('targetname', 'netname') if k in e}
            has[part] = own
        everyone = {part.names.get(n, n).lower() for part in self.parts for n in has[part]}
        for part in self.parts:
            called = set()
            for e in part.bsp.entities:
                keys = {k: v for k, v in e if k and v}
                manager = keys.get('classname') == 'multi_manager'
                called |= {k.partition('#')[0].lower() for k in keys if manager and k.lower() not in MANAGER_KEYS}
                called |= {v.lower() for k, v in keys.items() if k.lower() in CALLS}
            dead = sorted(n for n in called - has[part] if n in everyone and n not in part.names)
            for n in dead:
                part.names[n] = f'{n}_{part.map}'
            if dead:
                self.warnings.append(f'{part.map} calls names that it does not have, but another map: ' + ', '.join(dead))

    def run(self):
        self.place()
        if not self.whole:
            self.seams()
        gone = self.entities()
        if self.apart:
            self.spread()
        self.nowhere()
        for part in self.parts:
            part.run()
        # objects without a class: the game doesn't care, tools/blender reads them
        for mark, part, to, middle, landmark in self.gates:
            self.glb.root, self.glb.shift = part.map, np.zeros(3)
            self.glb.node('gates', f'{mark}: {part.map} to {to.map}', middle, extras={'gate': mark, 'to': to.map})
        if len(self.used) > 200:
            self.warnings.append(f'{len(self.used)} of 223 light styles are taken')
        for part in self.parts:
            if part.names:
                self.warnings.append(f'names of {part.map} that another map has, too: ' + ', '.join(f'{v}' for v in part.names.values() if v.lower() in {n.lower() for e in part.bsp.entities for k, n in e if k == 'targetname' and n} | {f'{n.lower()}_{part.map}' for e in part.bsp.entities for k, n in e if k == 'targetname' and n}))
        if gone:
            self.warnings.append('left out: ' + ', '.join(f'{n} {k}' for k, n in gone.items()))
        return self.glb


def matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], float).reshape(4, 4).T
    m = np.eye(4)
    x, y, z, w = node.get('rotation', (0, 0, 0, 1))
    m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(node.get('scale', (1, 1, 1)))
    m[:3, 3] = node.get('translation', (0, 0, 0))
    return m


def distance(p, triangles):
    """From a point to the nearest of many triangles."""
    a, b, c = triangles[:, 0], triangles[:, 1], triangles[:, 2]
    best = np.inf
    n = np.cross(b - a, c - a)
    length = np.linalg.norm(n, axis=1)
    fine = length > 1e-6
    a, b, c, n = a[fine], b[fine], c[fine], n[fine] / length[fine][:, None]
    away = np.einsum('ij,ij->i', p - a, n)
    q = p - n * away[:, None]
    inside = np.ones(len(a), bool)
    for u, v in ((a, b), (b, c), (c, a)):
        e = v - u
        inside &= np.einsum('ij,ij->i', np.cross(e, q - u), n) >= 0
        t = np.clip(np.einsum('ij,ij->i', p - u, e) / np.maximum(np.einsum('ij,ij->i', e, e), 1e-9), 0, 1)
        best = min(best, np.linalg.norm(u + e * t[:, None] - p, axis=1).min())
    return min(best, np.abs(away[inside]).min() if inside.any() else np.inf)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('maps', nargs='+', metavar='map', help='names of maps, or all')
    ap.add_argument('--name', help='what the new map is called (default: <map>x)')
    ap.add_argument('--join', metavar='NAME', help='make one map of them, called NAME. The first one has the start, the sun and the settings')
    ap.add_argument('--whole', action='store_true', help='with --join: cut nothing, to put the walls together by hand in Blender')
    ap.add_argument('--game', type=Path, help='the game folder (default: that of the active feature)')
    ap.add_argument('--out', type=Path, help='write to this folder instead of the maps of the game')
    ap.add_argument('--force', action='store_true', help='replace a world.glb that exists')
    args = ap.parse_args()
    if not args.game:
        root = Path(subprocess.run(['git', '-C', str(Path(__file__).resolve().parent), 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                                   capture_output=True, text=True, check=True).stdout.strip()).parent
        args.game = root / json.loads((root / 'work/active-feature.json').read_text(encoding='utf-8-sig'))['runtime']
    folder = args.game / 'HungerRedux/maps'
    maps = sorted(p.stem for p in folder.glob('*.bsp') if p.stem != 'menu') if args.maps == ['all'] else args.maps
    if args.name and len(maps) > 1:
        ap.error('--name is for one map')
    if not args.out and args.name and (folder / f'{args.name}.bsp').exists():
        ap.error(f'{args.name} is an original map: F10 would save into its scene file. Take another name')
    wads = Wads([args.game / 'HungerRedux', args.game / 'valve'])
    for m in maps:
        if not (folder / f'{m}.bsp').exists():
            ap.error(f'there is no {folder / m}.bsp')
    if args.join:
        if len(maps) < 2 or args.name:
            ap.error('--join NAME is for two or more maps')
        path = (args.out or folder) / args.join / 'world.glb'
        if (folder / f'{args.join}.bsp').exists():
            ap.error(f'{args.join} is an original map, take another name')
        if path.exists() and not args.force:
            raise SystemExit(f'{path} exists. It may have your changes: choose another name, or replace it with --force')
        started, j = time.time(), Joiner(args.game, maps, wads, args.whole)
        j.run().write(path)
        print(f'{" + ".join(p.map for p in j.parts)} -> {path}: {path.stat().st_size / 1e6:.1f} MB, {time.time() - started:.1f} s')
        for w in j.warnings:
            print('  ' + w)
        return
    for m in maps:
        name = args.name or (m if args.out else m + 'x')
        path = (args.out or folder) / name / 'world.glb'
        if path.exists() and not args.force:
            raise SystemExit(f'{path} exists. It may have your changes: choose another --name, or replace it with --force')
        started = time.time()
        c = Converter(args.game, m, wads)
        glb = c.run()
        glb.write(path)
        print(f'{m} -> {path}: {path.stat().st_size / 1e6:.1f} MB, {time.time() - started:.1f} s; '
              + ', '.join(f'{v} {k}' for k, v in c.notes.items()))
        if c.missing:
            print(f'  without a picture: {", ".join(sorted(c.missing))}')


if __name__ == '__main__':
    sys.exit(main())
