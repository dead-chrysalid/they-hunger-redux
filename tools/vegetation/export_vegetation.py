"""Export vegetation seeds from GoldSrc BSPs for RTGL1's procedural vegetation.

Writes rt/scenes/<map>/<map>.vegetation.json next to each exported scene:
  forestWalls: polygons of tree-card brush faces (e.g. {nm_tree_bkgd), with their normal
  trees:       positions of tree entities (cycler_tree_large, cycler_tree, tree sprites)
  ground:      up-facing faces of brush entities (func_wall, ...) with grass textures; the scene
               export leaves most brush entities out, and grass would skip them

usage: python export_vegetation.py <game dir with maps/> <rt dir> [map ...]
"""
import json, os, sys
from bsp30 import Bsp

FOREST_TEXTURES = {'{nm_tree_bkgd'}
# brush entities that move: the renderer moves the vegetation grown on them along
MOVING_CLASSES = {'func_rotating', 'func_door_rotating', 'func_train', 'func_tracktrain', 'func_pendulum'}
TREE_SPRITES = ('nm_tree',)


PLAYABLE_PREFIXES = ('info_node', 'info_player', 'monster_', 'weapon_', 'item_', 'ammo_', 'func_button', 'trigger_once', 'trigger_multiple')


def playable_points(b):
    pts = []
    for e in b.entities:
        cls = e.get('classname', '')
        if cls.startswith(PLAYABLE_PREFIXES) and 'origin' in e:
            pts.append([float(v) for v in e['origin'].split()])
        elif cls.startswith(('trigger_once', 'trigger_multiple')) and e.get('model', '').startswith('*'):
            m = b.models[int(e['model'][1:])]
            pts.append([(m[0] + m[3]) / 2, (m[1] + m[4]) / 2, (m[2] + m[5]) / 2])
    return pts


def front_votes(poly, n, pts):
    """(entities in front, entities behind) of a vertical wall face, within its lateral extent"""
    c = [sum(p[k] for p in poly) / len(poly) for k in range(3)]
    t = [-n[1], n[0], 0.0]
    tl = max((t[0] ** 2 + t[1] ** 2) ** 0.5, 1e-6)
    t = [t[0] / tl, t[1] / tl, 0]
    half = max(abs((p[0] - c[0]) * t[0] + (p[1] - c[1]) * t[1]) for p in poly)
    front = back = 0
    for q in pts:
        d = [q[k] - c[k] for k in range(3)]
        along = d[0] * t[0] + d[1] * t[1]
        dist = d[0] * n[0] + d[1] * n[1]
        if abs(along) > half + 256 or abs(d[2]) > 512 or abs(dist) > 1536:
            continue
        w = 1.0 / (1.0 + abs(dist) / 128.0)
        if dist > 4:
            front += w
        elif dist < -4:
            back += w
    return front, back


COVER_SKIP = ('aaatrigger', 'clip', 'sky', 'origin', '{invisible', 'null', 'hint', 'skip')


def gltf_forest_walls(gltf_path, pts):
    """the scene's own forest walls: glTF nodes named 'forest wall...' (quads drawn by the
    scene, not the BSP); trees grow away from the playable area's middle"""
    import math
    try:
        with open(gltf_path, encoding='utf-8') as f:
            g = json.load(f)
        with open(os.path.join(os.path.dirname(gltf_path), g['buffers'][0]['uri']), 'rb') as f:
            buf = f.read()
    except (OSError, ValueError, KeyError, IndexError):
        return []
    import struct

    def acc(i):
        a = g['accessors'][i]
        bv = g['bufferViews'][a['bufferView']]
        n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        fmt = {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}[a['componentType']]
        off = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
        vals = struct.unpack_from('<%d%s' % (a['count'] * n, fmt), buf, off)
        return [vals[k:k + n] for k in range(0, len(vals), n)] if n > 1 else list(vals)

    def rot(q, v):
        x, y, z, w = q
        m = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
             [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
             [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
        return [sum(m[r][c] * v[c] for c in range(3)) for r in range(3)]

    if pts:
        mid = [sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts)]
    else:
        mid = [0.0, 0.0]
    walls = []
    for node in g.get('nodes', []):
        if not node.get('name', '').startswith('forest wall') or 'mesh' not in node:
            continue
        q = node.get('rotation', [0, 0, 0, 1])
        s = node.get('scale', [1, 1, 1])
        t = node.get('translation', [0, 0, 0])
        for prim in g['meshes'][node['mesh']]['primitives']:
            pos = [[a + b for a, b in zip(rot(q, [v[0] * s[0], v[1] * s[1], v[2] * s[2]]), t)]
                   for v in acc(prim['attributes']['POSITION'])]
            idx = acc(prim['indices']) if 'indices' in prim else list(range(len(pos)))
            # one wall per plane: the triangles' points, ordered around the plane
            by_plane = {}
            for k in range(0, len(idx) - 2, 3):
                a, b, c = pos[idx[k]], pos[idx[k + 1]], pos[idx[k + 2]]
                u = [b[i] - a[i] for i in range(3)]
                v = [c[i] - a[i] for i in range(3)]
                n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
                l = math.sqrt(sum(x * x for x in n))
                if l < 1e-6 or abs(n[2] / l) > 0.3:
                    continue
                n = [x / l for x in n]
                key = (round(math.atan2(n[1], n[0]) * 90), round(sum(n[i] * a[i] for i in range(3)) / 8))
                key2 = (round(math.atan2(-n[1], -n[0]) * 90), round(-sum(n[i] * a[i] for i in range(3)) / 8))
                key = key if key2 not in by_plane else key2
                by_plane.setdefault(key, (n, []))[1].extend([a, b, c])
            for n, ps in by_plane.values():
                # its outline: extent along the wall and in height
                side = [n[1], -n[0], 0.0]
                al = [p[0] * side[0] + p[1] * side[1] for p in ps]
                lo, hi = min(al), max(al)
                z0, z1 = min(p[2] for p in ps), max(p[2] for p in ps)
                pl = sum(p[0] * n[0] + p[1] * n[1] for p in ps) / len(ps)
                def at(a, z):
                    return [round(side[0] * a + n[0] * pl, 2), round(side[1] * a + n[1] * pl, 2), round(z, 2)]
                poly = [at(lo, z0), at(hi, z0), at(hi, z1), at(lo, z1)]
                c = [sum(p[k] for p in poly) / 4 for k in range(2)]
                # which side is played: the playable points beside the wall (any height, the
                # scene's walls stand high), nearer ones counting more; else away from the middle
                half = (hi - lo) / 2 + 256
                fr = bk = 0.0
                nf = nb = 0
                for q in pts:
                    d = [q[0] - c[0], q[1] - c[1]]
                    if abs(d[0] * side[0] + d[1] * side[1]) > half:
                        continue
                    dist = d[0] * n[0] + d[1] * n[1]
                    if abs(dist) > 3000 or abs(dist) < 4:
                        continue
                    wgt = 1.0 / (1.0 + abs(dist) / 256.0)
                    if dist > 0:
                        fr += wgt
                        nf += 1
                    else:
                        bk += wgt
                        nb += 1
                # a clear majority only (played on both sides: away from the middle)
                both = min(nf, nb) > 2 and max(nf, nb) < 2 * min(nf, nb)
                if fr > 1.5 * bk + 0.05 and not both:
                    out = -1.0
                elif bk > 1.5 * fr + 0.05 and not both:
                    out = 1.0
                else:
                    out = 1.0 if (c[0] - mid[0]) * n[0] + (c[1] - mid[1]) * n[1] > 0 else -1.0
                walls.append({'p': poly, 'n': [round(n[0] * out, 4), round(n[1] * out, 4), 0.0], 'gltf': node['name'],
                              # the scene's walls are tall quads (sky above the tree line): trees
                              # about as tall as the wall, not the usual 1.4x
                              'heightScale': 0.55})
    return walls


def grass_textures(rt):
    try:
        with open(os.path.join(rt, 'data', 'vegetation.json'), encoding='utf-8') as f:
            return {m['texture'].lower() for m in json.load(f).get('grassMaterials', [])}
    except (OSError, ValueError, KeyError):
        return set()


def export(bsp_path, out_path, grass=frozenset(), gltf_walls=False):
    b = Bsp(bsp_path)
    walls, trees, ground, movers, covers = [], [], [], [], []
    pts = playable_points(b)
    for e in b.entities:
        cls = e.get('classname', '')
        model = e.get('model', '')
        if model.startswith('*'):
            mi = int(model[1:])
            ox, oy, oz = (float(v) for v in e.get('origin', '0 0 0').split())
            if mi > 0 and cls in MOVING_CLASSES:
                movers.append({'model': model, 'origin': [ox, oy, oz]})
            play = pts
            for f in b.model_faces(mi):
                tex = b.face_texture(f).lower()
                # brush entity tops (a hatch on the lawn): no grass under them
                if (mi > 0 and b.face_normal(f)[2] > 0.6 and tex not in grass and not tex.startswith(COVER_SKIP)
                        and not cls.startswith('trigger') and cls not in MOVING_CLASSES):
                    covers.append({'model': model, 'p': [[round(p[0] + ox, 2), round(p[1] + oy, 2), round(p[2] + oz, 2)]
                                                         for p in b.face_polygon(f)]})
                if grass and b.face_texture(f).lower() in grass and b.face_normal(f)[2] > 0.6:
                    ground.append({'model': model, 'texture': b.face_texture(f).lower(),
                                   'p': [[round(p[0] + ox, 2), round(p[1] + oy, 2), round(p[2] + oz, 2)]
                                         for p in b.face_polygon(f)]})
                if b.face_texture(f) in FOREST_TEXTURES:
                    poly = [[round(p[0] + ox, 2), round(p[1] + oy, 2), round(p[2] + oz, 2)] for p in b.face_polygon(f)]
                    n = [round(c, 4) for c in b.face_normal(f)]
                    if abs(n[2]) > 0.3:
                        continue
                    front, back = front_votes(poly, n, play)
                    # trees grow on the side of the face that is not playable
                    no_band = False
                    if front > 2.0 * back + 0.05:
                        side = [-n[0], -n[1], 0.0]
                    elif back > 2.0 * front + 0.05:
                        side = [n[0], n[1], 0.0]
                    else:
                        # unclear which side is played: still a card (the renderer replaces
                        # the engine's one), but no trees behind it
                        side, no_band = [-n[0], -n[1], 0.0], True
                    c = [sum(q[k] for q in poly) / len(poly) for k in range(3)]
                    dup = False
                    for w in walls:
                        if sum(w['n'][k] * side[k] for k in range(2)) > 0.98:
                            d = [c[k] - w['c'][k] for k in range(3)]
                            if abs(d[0] * side[0] + d[1] * side[1]) < 32 and abs(d[0] * side[1] - d[1] * side[0]) < 8 and abs(d[2]) < 8:
                                dup = True
                                break
                    if not dup:
                        w = {'p': poly, 'n': [round(side[0], 4), round(side[1], 4), 0.0], 'c': c}
                        if mi > 0:
                            w['model'] = model
                        # the face's own texture mapping, in texture units (u = s.p + s0), for the
                        # world position (the brush entity's origin folded in)
                        ti = b.texinfo[b.faces[f][4]]
                        _, tw, th = b.textures[ti[8]]
                        if tw and th:
                            sv, tv = ti[0:3], ti[4:7]
                            so = ti[3] - sum(sv[k] * (ox, oy, oz)[k] for k in range(3))
                            to = ti[7] - sum(tv[k] * (ox, oy, oz)[k] for k in range(3))
                            w['st'] = [round(x, 6) for x in (sv[0] / tw, sv[1] / tw, sv[2] / tw, so / tw,
                                                             tv[0] / th, tv[1] / th, tv[2] / th, to / th)]
                        if no_band:
                            w['noBand'] = True
                        walls.append(w)
        # cycler_tree_bleeding stays the game's own (killable) model
        if cls in ('cycler_tree_large', 'cycler_tree') or (cls == 'env_sprite' and any(s in model for s in TREE_SPRITES)):
            o = [float(v) for v in e.get('origin', '0 0 0').split()]
            trees.append({'origin': o, 'kind': cls, 'scale': float(e.get('scale', '1') or 1)})
    for w in walls:
        del w['c']
    if gltf_walls:
        gw = gltf_forest_walls(os.path.join(os.path.dirname(out_path), os.path.basename(out_path).split('.')[0] + '.gltf'), pts)
        # a side already in the file stays (checked in game, or set by hand)
        try:
            with open(out_path) as f:
                kept = {w['gltf']: w['n'] for w in json.load(f).get('forestWalls', []) if 'gltf' in w}
        except (OSError, ValueError):
            kept = {}
        for w in gw:
            old = kept.get(w['gltf'])
            if old and old[0] * w['n'][0] + old[1] * w['n'][1] < 0:
                w['n'] = [-w['n'][0], -w['n'][1], 0.0]
        walls += gw
    if not walls and not trees and not ground and not covers:
        return 0, 0, 0
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, 'w') as f:
        out = {'version': 0, 'forestWalls': walls, 'trees': trees, 'ground': ground}
        if covers:
            out['covers'] = covers
        used = {w.get('model') for w in walls} | {g['model'] for g in ground}
        movers = [m for m in movers if m['model'] in used]
        if movers:
            out['movers'] = movers
        json.dump(out, f, separators=(',', ':'))
    return len(walls), len(trees), len(ground)


if __name__ == '__main__':
    game, rt = sys.argv[1], sys.argv[2]
    # --gltf-walls: also grow the band behind the scene's own 'forest wall' meshes
    gltf_walls = '--gltf-walls' in sys.argv
    sys.argv = [a for a in sys.argv if a != '--gltf-walls']
    maps = sys.argv[3:] or sorted(os.path.splitext(m)[0] for m in os.listdir(os.path.join(game, 'maps')) if m.endswith('.bsp'))
    for m in maps:
        bsp = os.path.join(game, 'maps', m + '.bsp')
        scene = os.path.join(rt, 'scenes', m)
        if not os.path.isfile(bsp) or not os.path.isdir(scene):
            continue
        w, t, g = export(bsp, os.path.join(scene, m + '.vegetation.json'), grass_textures(rt), gltf_walls)
        if w or t or g:
            print(f'{m}: {w} forest faces, {t} trees, {g} ground faces')
