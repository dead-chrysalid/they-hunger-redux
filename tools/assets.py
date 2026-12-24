"""The library of the asset browser (F10, Map building, Assets): lamps, furniture, crates and signs from the original maps.

    python tools/assets.py find [--out folder]      pictures of everything small in the maps, to choose from
    python tools/assets.py make [--out folder]      what tools/assets.txt lists -> work/assets-library/<category>/<name>.glb, .json, .png
    python tools/assets.py sheet [category ...]     the finished library as pictures of 60 each

The original maps are only read. The library has parts of the mod in it: it belongs in the private content repository.
See docs/map-editor.md, Assets.
"""
import argparse
import hashlib
import importlib.util
import io
import json
import math
import re
import shutil
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / 'viewmodels')]
import regress as R             # noqa: E402

spec = importlib.util.spec_from_file_location('bsp_to_glb', HERE / 'bsp-to-glb.py')
B = importlib.util.module_from_spec(spec)
spec.loader.exec_module(B)

GAME = R.ROOT / 'work/lighting'
LIBRARY = R.ROOT / 'work/assets-library'
LIST = HERE / 'assets.txt'
CATEGORIES = ('lamps', 'furniture', 'containers', 'kitchen_bath', 'office', 'machines', 'doors', 'signs', 'decoration', 'plants', 'other')
SMALL = 208                             # units: nothing larger is an asset
PICTURE = 96
PLAIN = re.compile(r'(nm_(wood|metal|conc|glass|rock|mtl|cop|wall|misc|fabric|bricks|rub)\d|black|brick|generic\d|glass|silo|crete|tnnl_lgtbrd|drkm|basewall|chrome|~?nm_(red|blue|green)|out_(w|pav)|frost|rt_|trrm_)')
UNSEEN = {'aaatrigger', 'trigger', 'clip', 'null', 'nodraw', 'origin', 'sky', '{invisible', 'hint', 'skip'}
NOT_ASSETS = re.compile(r'trigger_|func_(ladder|monsterclip|water|traincontrols|tankcontrols|mortar)|env_|func_conveyor|item_|info_')
SOLID_CLASSES = {'func_wall', 'func_wall_toggle', 'func_friction', 'func_train', 'func_tank', 'func_trackchange', 'func_plat', 'func_tracktrain'}
# keys that stay with an asset. Names and targets belong to the map it comes from
KEYS = {
    'func_breakable': ('material', 'health', 'explosion', 'gibmodel', 'explodemagnitude', 'rendermode', 'renderamt', 'rendercolor'),
    'func_pushable': ('material', 'health', 'friction', 'buoyancy', 'size', 'spawnflags', 'explosion'),
    'func_door': ('speed', 'wait', 'lip', 'movesnd', 'stopsnd', 'angles', 'angle', 'spawnflags', 'dmg'),
    'func_door_rotating': ('speed', 'wait', 'distance', 'movesnd', 'stopsnd', 'spawnflags', 'dmg'),
    'func_button': ('speed', 'wait', 'lip', 'sounds', 'angles', 'angle', 'spawnflags'),
    'func_rot_button': ('speed', 'wait', 'distance', 'sounds', 'spawnflags'),
    'func_rotating': ('speed', 'volume', 'fanfriction', 'sounds', 'message', 'spawnflags'),
}


# --- the maps -----------------------------------------------------------------------------------------------------------

class Part:
    """A brush entity: its faces as (texture, corners, uv), in the places of its map"""

    def __init__(self, bsp, number, keys):
        m = bsp.models[number]
        self.map, self.number, self.keys, self.cls = bsp.name, number, keys, keys.get('classname', '')
        self.origin = np.array((B.numbers(keys.get('origin')) + [0, 0, 0])[:3])
        self.faces = []
        for f in bsp.faces[m['first']:m['first'] + m['count']]:
            info = bsp.texinfo[f['info']]
            name, width, height, _ = bsp.textures[info['texture']]
            if name in UNSEEN or name.startswith(('!', '*')):
                continue
            p = bsp.polygon(f)
            if len(p) < 3:
                continue
            s, t = info['s'].astype(float), info['t'].astype(float)
            uv = np.column_stack([(p @ s[:3] + s[3]) / width, (p @ t[:3] + t[3]) / height])
            normal = bsp.normals[f['plane']] * (-1 if f['side'] else 1)
            self.faces.append((name, p + self.origin, uv - np.floor(uv.min(axis=0)), normal))
        if self.faces:
            points = np.concatenate([f[1] for f in self.faces])
            self.mins, self.maxs = points.min(axis=0), points.max(axis=0)
            self.size = self.maxs - self.mins

    @property
    def id(self):
        return f'{self.map}*{self.number}'


def walls_around(tree, mins, maxs):
    """How much of the map touches each side of a box: +x -x +y -y +z -z"""
    out = []
    for axis in range(3):
        for side in (1, -1):
            u, v = [np.linspace(mins[k] + 1, maxs[k] - 1, 5) for k in range(3) if k != axis]
            p = np.zeros((25, 3))
            p[:, axis] = maxs[axis] + 2 if side > 0 else mins[axis] - 2
            p[:, [k for k in range(3) if k != axis]] = np.array(np.meshgrid(u, v)).reshape(2, -1).T
            out.append(float((tree.contents(p) == B.SOLID).mean()))
    return out


def lamps_of(name):
    """The lights as last saved with F10, in the numbers of a map: place, color, strength (the last number of _light) ..."""
    path = GAME / f'rt/scenes/{name}/{name}.gltf'
    if not path.exists():
        return []
    g = json.loads(path.read_text(encoding='utf-8'))
    extras, found = g.get('extras', {}), []
    if extras.get('rt_suppress_original_lights'):
        source = [(l['type'], [c / 255 for c in l['color']], l['intensity'], l['position'], l['direction'], (l['innerConeAngle'], l['outerConeAngle']), l)
                  for l in extras.get('rt_editor_lights', [])]
    else:
        lights, source = g.get('extensions', {}).get('KHR_lights_punctual', {}).get('lights', []), []
        for n in g.get('nodes', []):
            i = n.get('extensions', {}).get('KHR_lights_punctual', {}).get('light')
            if i is not None:
                l, m = lights[i], B.matrix(n)
                spot = l.get('spot', {})
                source.append((l['type'], l.get('color', [1, 1, 1]), l.get('intensity', 1) * 4 * math.pi, m[:3, 3], -m[:3, 2],
                               (spot.get('innerConeAngle', 0), spot.get('outerConeAngle', math.pi / 4)), l.get('extras', {})))
    for kind, color, strength, at, forward, cones, more in source:
        if kind == 'directional' or more.get('ambient', 0) > 0:
            continue
        # as Converter.scene and mesh_map.c would do it one after the other
        found.append({'kind': kind, 'at': [float(v) for v in at], 'color': [round(float(c) * 255) for c in color],
                      'strength': float(strength) / B.SCENE_LAMP * 4 * math.pi * 255 / 100000, 'radius': float(more.get('rt_source_radius', 2)),
                      'forward': [float(v) for v in forward], 'cones': [math.degrees(c) for c in cones], 'style': int(more.get('lightstyle', 0) or 0)})
    return found


def read_map(name):
    """All small parts of a map, those that touch each other put together. Returns groups of parts"""
    bsp = B.Bsp(GAME / f'HungerRedux/maps/{name}.bsp')
    bsp.name = name
    tree, parts = B.Tree(bsp, 0), []
    for keys in map(dict, bsp.entities):
        model = keys.get('model', '')
        if re.fullmatch(r'\*\d+', model) and not NOT_ASSETS.match(keys.get('classname', '')):
            p = Part(bsp, int(model[1:]), keys)
            if p.faces and p.size.max() <= SMALL:
                parts.append(p)
    lamps = lamps_of(name)
    for p in parts:
        p.walls = walls_around(tree, p.mins, p.maxs)
        p.lamps = [l for l in lamps if (np.array(l['at']) > p.mins - 20).all() and (np.array(l['at']) < p.maxs + 20).all()]
        p.touches = [q.number for q in parts if q is not p and (q.mins <= p.maxs + 1.1).all() and (q.maxs >= p.mins - 1.1).all()]
    return parts


def all_parts():
    names = sorted((p.stem for p in (GAME / 'HungerRedux/maps').glob('*.bsp') if p.stem != 'menu'), key=lambda n: (len(n), n))
    with ProcessPoolExecutor(8) as pool:
        return {n: {p.number: p for p in parts} for n, parts in zip(names, pool.map(read_map, names))}


# --- shapes that are the same -------------------------------------------------------------------------------------------

def turned(points, quarter):
    c, s = ((1, 0), (0, 1), (-1, 0), (0, -1))[quarter % 4]
    p = np.array(points, float)
    return np.column_stack([p[:, 0] * c - p[:, 1] * s, p[:, 0] * s + p[:, 1] * c, p[:, 2]])


def signature(parts):
    """The same for the same thing in another place, turned by a quarter or not"""
    faces, best = [f for p in parts for f in p.faces], None
    names = [re.sub(r'^\+[a0]~?|^~', '', f[0]) for f in faces]
    for quarter in range(4):
        points = [turned(f[1], quarter) for f in faces]
        low = np.concatenate(points).min(axis=0)
        rows = sorted((n, sorted(map(tuple, np.round((p - low) / 2).astype(int).tolist()))) for n, p in zip(names, points))
        text = repr(rows)
        best = text if best is None else min(best, text)
    return hashlib.md5(best.encode()).hexdigest()


def groups_of(parts):
    """[[parts]]: each on its own, and what touches put together when it stays small"""
    out, seen = [[p] for p in parts.values()], set()
    for start in parts.values():
        if start.number in seen:
            continue
        found, todo = {}, [start.number]
        while todo:
            n = todo.pop()
            if n not in found:
                found[n] = parts[n]
                todo += parts[n].touches
        seen |= found.keys()
        if len(found) > 1:
            out.append(sorted(found.values(), key=lambda p: p.number))
    return out


def box(parts):
    return np.min([p.mins for p in parts], axis=0), np.max([p.maxs for p in parts], axis=0)


# --- pictures -----------------------------------------------------------------------------------------------------------

class Textures:
    def __init__(self):
        self.wads, self.own, self.known, self.pngs = B.Wads([GAME / 'HungerRedux', GAME / 'valve']), {}, {}, {}

    def add(self, bsp):
        for name, _, _, stored in bsp.textures:
            if stored:
                self.own.setdefault(name, stored)

    def png(self, name):
        if name in self.pngs:
            file = io.BytesIO()
            self.pngs[name].save(file, 'PNG')
            return file.getvalue()
        stored = self.own.get(name) or self.wads.find(name)
        return B.picture(*stored, name.startswith('{'))[2] if stored else None

    def pixels(self, name):
        if name not in self.known:
            png = self.png(name)
            self.known[name] = np.asarray(Image.open(io.BytesIO(png)).convert('RGBA'), float) if png else np.full((8, 8, 4), 160.0)
        return self.known[name]


def draw(faces, textures, size=PICTURE, yaw=32, pitch=24):
    """faces: [(texture, corners clockwise, uv, normal)]. Seen from +X, a little from the side and from above"""
    big, a, b = size * 2, math.radians(yaw), math.radians(pitch)
    toward = np.array([math.cos(b) * math.cos(a), math.cos(b) * math.sin(a), math.sin(b)])
    right = np.array([-math.sin(a), math.cos(a), 0])
    up = np.cross(toward, right)
    points = np.concatenate([f[1] for f in faces])
    x, y = points @ right, points @ up
    middle = np.array([(x.min() + x.max()) / 2, (y.min() + y.max()) / 2])
    scale = big * 0.9 / max(np.ptp(x), np.ptp(y), 1)
    color, depth = np.zeros((big, big, 4)), np.full((big, big), -1e9)
    sun = np.array([0.45, -0.35, 0.82])
    for name, p, uv, normal in faces:
        if normal @ toward <= 0 and not name.startswith('{'):
            continue
        shade = 1.0 if '~' in name else 0.62 + 0.42 * max(0, (normal if normal @ toward > 0 else -normal) @ sun)
        s = np.column_stack([(p @ right - middle[0]) * scale + big / 2, big / 2 - (p @ up - middle[1]) * scale])
        d, picture = p @ toward, textures.pixels(name)
        for k in range(2, len(p)):
            i = [0, k - 1, k]
            q, low, high = s[i], np.floor(s[i].min(axis=0)).astype(int), np.ceil(s[i].max(axis=0)).astype(int)
            low, high = np.maximum(low, 0), np.minimum(high, big - 1)
            area = (q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[2][0] - q[0][0]) * (q[1][1] - q[0][1])
            if abs(area) < 1e-6 or (high < low).any():
                continue
            gx, gy = np.meshgrid(np.arange(low[0], high[0] + 1) + 0.5, np.arange(low[1], high[1] + 1) + 0.5)
            w1 = ((gx - q[0][0]) * (q[2][1] - q[0][1]) - (q[2][0] - q[0][0]) * (gy - q[0][1])) / area
            w2 = ((q[1][0] - q[0][0]) * (gy - q[0][1]) - (gx - q[0][0]) * (q[1][1] - q[0][1])) / area
            w0 = 1 - w1 - w2
            z = w0 * d[0] + w1 * d[k - 1] + w2 * d[k]
            part = depth[low[1]:high[1] + 1, low[0]:high[0] + 1]
            u, v = [w0 * uv[0][j] + w1 * uv[k - 1][j] + w2 * uv[k][j] for j in (0, 1)]
            texel = picture[(v % 1 * picture.shape[0]).astype(int) % picture.shape[0], (u % 1 * picture.shape[1]).astype(int) % picture.shape[1]]
            hit = (w0 >= -1e-3) & (w1 >= -1e-3) & (w2 >= -1e-3) & (z > part) & (texel[..., 3] > 127)
            part[hit] = z[hit]
            color[low[1]:high[1] + 1, low[0]:high[0] + 1][hit] = np.column_stack([np.minimum(texel[hit][:, :3] * shade * 1.25 + 8, 255), np.full(hit.sum(), 255)])
    back = np.array([52.0, 56, 64])
    alpha = color[..., 3:] / 255
    flat = (color[..., :3] * alpha + back * (1 - alpha)).reshape(size, 2, size, 2, 3).mean(axis=(1, 3))
    return Image.fromarray(flat.astype(np.uint8))


def sheets(pictures, titles, out, columns=12, rows=8, cell=(PICTURE + 14, PICTURE + 30)):
    from PIL import ImageFont
    font = ImageFont.load_default(10)
    for old in out.parent.glob(out.name + '-*.png'):
        old.unlink()
    for page in range(0, len(pictures), columns * rows):
        sheet = Image.new('RGB', (columns * cell[0], rows * cell[1]), (24, 26, 30))
        pen = ImageDraw.Draw(sheet)
        for i, (p, t) in enumerate(zip(pictures[page:page + columns * rows], titles[page:page + columns * rows])):
            x, y = i % columns * cell[0], i // columns * cell[1]
            sheet.paste(p, (x + 7, y + 2))
            pen.text((x + 4, y + PICTURE + 4), t, fill='yellow', font=font)
        sheet.save(f'{out}-{page // (columns * rows):02}.png')
        print(f'{out}-{page // (columns * rows):02}.png')


# --- choosing -----------------------------------------------------------------------------------------------------------

def back_side(parts):
    """Quarters to turn it by, so that its back, the side at a wall, is at -X"""
    mins, maxs = box(parts)
    size, sides = np.maximum(maxs - mins, 1), [0.0] * 4
    for p in parts:
        for k in range(4):          # +x -x +y -y: a part only counts if it reaches that side
            axis = k // 2
            if abs((p.maxs if k % 2 == 0 else p.mins)[axis] - (maxs if k % 2 == 0 else mins)[axis]) < 2:
                sides[k] = max(sides[k], p.walls[k] * (p.size[1 - axis] * p.size[2]) / (size[1 - axis] * size[2]))
    best = int(np.argmax(sides))
    return (0, sides[best]) if sides[best] < 0.3 else ({1: 0, 2: 1, 0: 2, 3: 3}[best], sides[best])


def find(out):
    maps, textures, kinds = all_parts(), Textures(), {}
    for parts in maps.values():
        for group in groups_of(parts):
            mins, maxs = box(group)
            if (maxs - mins).max() > SMALL or len(group) > 24:
                continue
            kinds.setdefault(signature(group), []).append(group)
    for n in maps:
        textures.add(B.Bsp(GAME / f'HungerRedux/maps/{n}.bsp'))
    print(sum(map(len, maps.values())), 'small parts,', len(kinds), 'different ones, alone or together')
    # a part that is only ever seen with the same others is not worth a look of its own
    together = Counter()
    for groups in kinds.values():
        if len(groups[0]) > 1:
            for g in groups:
                together.update(p.id for p in g)
    chosen = []
    for groups in kinds.values():
        g = groups[0]
        size = box(g)[1] - box(g)[0]
        faces = [f for p in g for f in p.faces]
        # shards, and boards of a material that says nothing
        if len(g) == 1 and (len(faces) < 6 or len(faces) == 6 and len(groups) < 6 and all(PLAIN.match(f[0]) for f in faces)):
            continue
        if np.sort(size)[1] < 5 or len({tuple(np.round(f[3], 1)) for f in faces}) < 4 and size.max() < 24:
            continue
        chosen.append((groups, size, faces))
    chosen.sort(key=lambda c: (-min(len(c[0]), 6), sorted(Counter(f[0] for f in c[2]).items(), key=lambda t: -t[1])[0][0], -c[1].max()))
    pictures, titles, index = [], [], []
    for groups, size, faces in chosen:
        g = groups[0]
        quarter = back_side(g)[0]
        pictures.append(draw([(n, turned(p, quarter), uv, turned([m], quarter)[0]) for n, p, uv, m in faces], textures))
        titles.append(f'{len(pictures) - 1} x{len(groups)} {"L" if any(p.lamps for h in groups for p in h) else ""}{"%dx%dx%d" % tuple(size)} {g[0].cls[5:10]}')
        index.append({'parts': [p.id for p in g], 'count': len(groups), 'size': size.round().tolist(), 'class': Counter(p.cls for p in g).most_common(1)[0][0],
                      'textures': [t for t, _ in Counter(f[0] for f in faces).most_common(4)], 'alone': len(g) == 1 and together[g[0].id] == 0})
    out.mkdir(parents=True, exist_ok=True)
    (out / 'found.json').write_text(json.dumps(index, indent=0))
    sheets(pictures, titles, out / 'found')


def read_list():
    out = []
    for line in LIST.read_text(encoding='utf-8').splitlines():
        line, _, more = line.split('#')[0].partition('|')
        if line.split():
            name, *parts = line.split()
            out.append((name, parts, more.split()))
    return out


def mirrored(faces):
    """Is the largest picture that looks to the front the wrong way around?"""
    front = [f for f in faces if f[3][0] > 0.7]
    if not front:
        return False
    _, p, uv, _ = max(front, key=lambda f: B.area(f[1]))
    a, b, c = p[1] - p[0], p[2] - p[0], (uv[1] - uv[0], uv[2] - uv[0])
    # u to the right (+y) and v down
    return (a[1] * b[2] - b[1] * a[2]) * (c[0][0] * c[1][1] - c[1][0] * c[0][1]) > 0


def stands_on(instances):
    """floor, wall or ceiling, by most of the places in the maps"""
    votes = Counter()
    for parts in instances:
        mins, maxs = box(parts)
        low = max((p.walls[5] for p in parts if p.mins[2] < mins[2] + 2), default=0)
        high = max((p.walls[4] for p in parts if p.maxs[2] > maxs[2] - 2), default=0)
        side = back_side(parts)[1]
        votes['floor' if low > 0.3 or max(low, high, side) < 0.3 else 'ceiling' if high > 0.3 else 'wall'] += 1
    return votes.most_common(1)[0][0]


def rounded(v, digits=3):
    return [round(float(x), digits) + 0.0 for x in v]


def lights_of(parts, quarter, origin):
    mins, maxs = box(parts)
    near = {}
    for p in parts:
        for l in p.lamps:
            at = np.array(l['at'])
            away = np.linalg.norm(np.maximum(0, np.maximum(mins - at, at - maxs)))
            if away < 14:
                near[tuple(l['at'])] = (away, l)
    out = []
    for away, l in sorted(near.values(), key=lambda t: t[0])[:4]:
        light = {'at': rounded(turned([l['at']], quarter)[0] - origin), 'color': l['color'], 'strength': round(l['strength'], 2), 'radius': round(l['radius'], 2)}
        if l['kind'] == 'spot':
            light.update(forward=rounded(turned([l['forward']], quarter)[0]), cones=rounded(l['cones'], 1))
        if 0 < l['style'] < 13:
            light['style'] = l['style']
        out.append(light)
    return out


def write(out, name, faces, facts, textures):
    """faces: [(texture, corners clockwise, uv, normal)] from the origin of the asset"""
    glb, parts = B.Glb(), defaultdict(list)
    for texture, p, uv, _ in faces:
        png = textures.png(texture)
        material = glb.material(texture, png, None if png else [0.6, 0.6, 0.6, 1], texture.startswith('{'))
        parts[material].append((p, uv, [i for k in range(2, len(p)) for i in (0, k, k - 1)]))
    title = name.split('/')[1]
    glb.node('asset', title, mesh=glb.mesh(title, parts))
    glb.write(out / f'{name}.glb')
    points = np.concatenate([f[1] for f in faces])
    facts = {'name': title.replace('_', ' '), 'category': name.split('/')[0], **facts, 'mins': rounded(points.min(axis=0)), 'maxs': rounded(points.max(axis=0)),
             'faces': sum(len(f[1]) - 2 for f in faces)}
    (out / f'{name}.json').write_text(json.dumps(facts, indent=1), encoding='utf-8')
    yaw, pitch = (32, -20) if facts['on'] == 'ceiling' else (32, 24)
    image = draw(faces, textures, yaw=yaw, pitch=pitch)
    image.save(out / f'{name}.png')
    return image


def around(first, faces):
    """Walls of the map that belong to it: a table top, the frame of a bed"""
    mins, maxs = box(first)
    bsp = B.Bsp(GAME / f'HungerRedux/maps/{first[0].map}.bsp')
    bsp.name = first[0].map
    world = Part(bsp, 0, {})
    return [f for f in world.faces if (f[1].min(axis=0) > mins - 5).all() and (f[1].max(axis=0) < maxs + 5).all()]


def make_brushes(name, parts, options, maps, kinds):
    """The best of all places where this thing is"""
    first = [maps[m][int(n)] for m, n in (p.split('*') for p in parts)]
    instances = kinds.get(signature(first), [first])

    def worth(g):
        quarter = back_side(g)[0]
        faces = [(n, turned(p, quarter), uv, turned([m], quarter)[0]) for q in g for n, p, uv, m in q.faces]
        return (sum(1 for q in g if q.lamps) > 0 and name.startswith('lamps')) * 4 + (not mirrored(faces)) * 2 + (g is first)
    g = first if 'near' in options else max(instances, key=worth)
    quarter, on = back_side(g)[0], next((o for o in options if o in ('floor', 'wall', 'ceiling')), None) or stands_on(instances)
    quarter = (quarter + next((int(o[4:]) // 90 for o in options if o.startswith('turn')), 0)) % 4
    if name.startswith('doors/'):
        on, size = 'floor', turned([np.subtract(*reversed(box(g)))], quarter)[0]
        quarter = (quarter + (abs(size[0]) > abs(size[1]))) % 4     # to be seen from the front
    faces = [f for q in g for f in q.faces]
    if 'near' in options:
        faces += around(g, faces)
    faces = [(n, turned(p, quarter), uv, turned([m], quarter)[0]) for n, p, uv, m in faces]
    points = np.concatenate([f[1] for f in faces])
    low, high = points.min(axis=0), points.max(axis=0)
    origin = np.array([(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2]])
    faces = [(n, p - origin, uv, m) for n, p, uv, m in faces]

    # what it is in the game: walls and floors are the map itself, only what does something is an entity
    main = max(g, key=lambda q: float(np.prod(np.maximum(q.size, 1))))
    cls = next((o for o in options if o == 'world' or o.startswith('func_')), None) or main.cls
    others = {q.cls for q in g} - {main.cls}
    if cls not in KEYS or cls in ('func_breakable', 'func_pushable') and others - {'func_illusionary'}:
        cls = 'world'
    if cls == 'func_button' and not re.search('button|switch|panel', name):
        cls = 'world'                   # radios and speakers: a trigger that plays a sound was behind them
    if cls == 'func_breakable' and int(float(main.keys.get('spawnflags', 0) or 0)) & 1:
        cls = 'world'                   # only a trigger breaks it
    keys = {k: main.keys[k] for k in KEYS.get(cls, ()) if main.keys.get(k) and main.keys[k] not in ('0', '0 0 0', '0 0 0 0')}
    facts = {'class': cls, 'on': on}
    if cls == 'world' and all(q.cls == 'func_illusionary' for q in g):
        facts['solid'] = 0
    if cls in ('func_door', 'func_button'):
        yaw = float((B.numbers(keys.pop('angles', '')) + [0, 0])[1]) if 'angles' in keys else 0
        yaw = float((B.numbers(keys.pop('angle', '')) + [yaw])[0])
        keys['angle'] = f'{yaw if yaw < 0 else (yaw + quarter * 90) % 360:g}'
    if cls in B.TURNING:
        facts['pivot'] = rounded(turned([main.origin], quarter)[0] - origin)
    if keys:
        facts['keys'] = keys
    lights = [] if 'nolight' in options else lights_of(g, quarter, origin)
    if name.startswith('lamps') and not lights and 'nolight' not in options:
        bright = [f[1].mean(axis=0) + f[3] * 3 for f in faces if '~' in f[0] or 'light' in f[0]] or [(points.mean(axis=0) - origin)]
        lights = [{'at': rounded(np.mean(bright, axis=0)), 'color': [255, 214, 160], 'strength': 20, 'radius': 2}]
        facts['light is a guess'] = 1
    if name.startswith('lamps'):
        for l in lights:                # some were only right for the one place they were tuned for
            l['strength'] = min(max(l['strength'], 3), 60)
    if lights and (name.startswith(('lamps', 'signs')) or 'lamp' in options):
        facts['lights'] = lights
    facts['from'] = [q.id for q in g]
    facts['seen'] = len(instances)
    return faces, facts


def make_model(path, textures):
    import goldsrc_mdl
    file = next(f for f in (GAME / 'HungerRedux' / path, GAME / 'valve' / path) if f.exists())
    m = goldsrc_mdl.read_mdl(str(file))
    t = m if m.textures else goldsrc_mdl.read_mdl(str(file)[:-4] + 't.mdl')
    pose = np.array(m.world_transforms(m.sequences[0].frames[0][0]))
    faces, stem = [], Path(path).stem
    for body in m.bodyparts:
        for mesh in body.models[0].meshes:
            number = t.skinfamilies[0][mesh.skinref]
            picture = t.textures[number]
            name = f'{stem[:12]}_{number}'
            colors = np.frombuffer(picture.palette, np.uint8).reshape(256, 3)[np.frombuffer(picture.pixels, np.uint8).reshape(picture.height, picture.width)]
            textures.known[name] = np.dstack([colors, np.full(colors.shape[:2], 255)]).astype(float)
            textures.pngs[name] = Image.fromarray(colors)
            for tri in mesh.triangles:
                p = np.array([pose[v.bone][:3, :3] @ np.array(v.pos) + pose[v.bone][:3, 3] for v in tri[::-1]])
                n = np.cross(p[2] - p[0], p[1] - p[0])
                if np.linalg.norm(n) > 1e-6:
                    faces.append((name, p, np.array([(v.s / picture.width, v.t / picture.height) for v in tri[::-1]]), n / np.linalg.norm(n)))
    facts = {'class': 'world', 'on': 'floor', 'from': [path]}
    return faces, facts


def make(out):
    maps, textures, kinds = all_parts(), Textures(), {}
    for n, parts in maps.items():
        textures.add(B.Bsp(GAME / f'HungerRedux/maps/{n}.bsp'))
        for group in groups_of(parts):
            if len(group) <= 24:
                kinds.setdefault(signature(group), []).append(group)
    for c in CATEGORIES:
        shutil.rmtree(out / c, ignore_errors=True)
    done, names = Counter(), set()
    for name, parts, options in read_list():
        category = name.split('/')[0]
        if category not in CATEGORIES or name in names:
            raise SystemExit(f'{LIST.name}: {name} is there twice, or its category is unknown')
        names.add(name)
        (out / category).mkdir(parents=True, exist_ok=True)
        faces, facts = make_model(parts[0], textures) if parts[0].endswith('.mdl') else make_brushes(name, parts, options, maps, kinds)
        write(out, name, faces, facts, textures)
        done[category] += 1
    print(f'{sum(done.values())} assets in {out}:', ', '.join(f'{c} {done[c]}' for c in CATEGORIES))


def sheet(out, wanted):
    found = [f for c in wanted or CATEGORIES for f in sorted((out / c).glob('*.json'))]
    facts = [json.loads(f.read_text(encoding='utf-8')) for f in found]
    title = lambda d: f'{d["name"][:17]}\n{d["class"].replace("func_", "")[:9]} {d["on"]}{" L%d" % len(d["lights"]) if "lights" in d else ""}'
    to = R.ROOT / 'work/assets-found'
    to.mkdir(exist_ok=True)
    sheets([Image.open(f.with_suffix('.png')) for f in found], [title(d) for d in facts], to / 'assets')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('find', 'make', 'sheet'))
    ap.add_argument('more', nargs='*')
    ap.add_argument('--out', type=Path)
    a = ap.parse_args()
    if a.what == 'find':
        find(a.out or R.ROOT / 'work/assets-found')
    elif a.what == 'make':
        make(a.out or LIBRARY)
    else:
        sheet(a.out or LIBRARY, a.more)


if __name__ == '__main__':
    main()
