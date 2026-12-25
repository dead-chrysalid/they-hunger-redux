"""Which weather and which sun is where in a joined map: <map>.zones.json for the renderer, made from the layout.

    python tools/weather_zones.py episode1          # prints them; mega.py build makes them by itself

Every original map had its own weather and sun. The space is divided with as few straight cuts as possible, so that each part has
the floors of one area. mapsrc/<name>/zones.json, if there is one, is used as it is instead: changes from the F10 window belong there.
"""
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mega                     # noqa: E402
import blender_map as BM        # noqa: E402

FAR = 65536.0


def suns(maps):
    """map -> sun as the scene file (or the map itself) has it; those without one get that of a map with the same kind of sky"""
    tool, found, like = BM.converter(), {}, {}
    for name in maps:
        text = tool.Bsp(mega.RUNTIME / f'HungerRedux/maps/{name}.bsp').entities
        entities = [dict(e) for e in text]
        sky = next((e.get('skyname', '').lower() for e in entities if e.get('classname') == 'worldspawn'), '')
        old = next((e.get('_light') for e in entities if e.get('classname') == 'light_environment'), None)
        like[name] = (sky, old)
        path = mega.RUNTIME / f'rt/scenes/{name}/{name}.gltf'
        g = json.loads(path.read_text(encoding='utf-8')) if path.exists() else {}
        lights = g.get('extensions', {}).get('KHR_lights_punctual', {}).get('lights', [])
        forward = color = None
        edited = [l for l in g.get('extras', {}).get('rt_editor_lights', []) if l['type'] == 'directional'] if g.get('extras', {}).get('rt_suppress_original_lights') else None
        if edited:
            forward, color, strength = edited[0]['direction'], [c / 255 for c in edited[0]['color']], edited[0]['intensity']
        elif edited is None:
            for n in g.get('nodes', ()):
                i = n.get('extensions', {}).get('KHR_lights_punctual', {}).get('light')
                if i is not None and lights[i]['type'] == 'directional':
                    forward, color, strength = -tool.matrix(n)[:3, 2], lights[i].get('color', [1, 1, 1]), lights[i].get('intensity', 1)
                    break
        if color is not None:
            forward = np.array(forward, float) / np.linalg.norm(forward)
            found[name] = {'color': [round(float(c), 4) for c in color], 'intensity': round(float(strength), 3),
                           'pitch': round(math.degrees(math.asin(forward[2])), 1), 'yaw': round(math.degrees(math.atan2(forward[1], forward[0])), 1)}
    for name in maps:
        if name not in found:
            near = [n for n in found if like[n] == like[name]] or [n for n in found if like[n][0] == like[name][0]] or list(found)
            if near:
                found[name] = found[min(near, key=lambda n: abs(maps.index(n) - maps.index(name)))]
    return found, {n: s for n, (s, _) in like.items()}


def floors(facts, areas):
    """Points a little above the floors of each area"""
    points, owner = [], []
    for e in facts:
        if e['root'] not in areas or 'f' not in e or e.get('keys', {}).get('classname') or e['name'].endswith((' sky', 'invisible walls')):
            continue
        v = np.array(e['v'], float).reshape(-1, 3)
        for f in e['f']:
            p = v[f]
            n = np.cross(p[1] - p[0], p[2] - p[0])
            size = np.linalg.norm(n)
            if size < 1 or n[2] / size < 0.6:
                continue
            for i in range(2, len(p)):
                a, b, c = p[0], p[i - 1], p[i]
                many = min(40, 1 + int(np.linalg.norm(np.cross(b - a, c - a)) / 2 / 128 ** 2))
                r = np.random.default_rng(len(points)).random((many, 2))
                r[r.sum(1) > 1] = 1 - r[r.sum(1) > 1]
                points += list(a + r[:, :1] * (b - a) + r[:, 1:] * (c - a) + (0, 0, 40))
                owner += [areas.index(e['root'])] * many
    return np.array(points), np.array(owner)


def divide(points, owner, count, low, high, depth=0):
    """(low, high, area): cuts until (nearly) everything in a part is of one area"""
    has = np.bincount(owner, minlength=count)
    main = int(has.argmax())
    wrong = len(owner) - has[main]
    if wrong <= max(1, 0.004 * len(owner)) or depth > 9:
        return [(low, high, main)]
    best = None
    for axis in range(3):
        order = np.argsort(points[:, axis], kind='stable')
        x, o = points[order, axis], owner[order]
        left = np.cumsum(np.eye(count, dtype=int)[o], axis=0)
        right = left[-1] - left
        bad = len(o) - left.max(1) - right.max(1)
        gap = np.append(x[1:] - x[:-1], 0)
        bad = np.where(gap > 1, bad, len(o))[:-1]
        if not len(bad):
            continue
        least = bad.min()
        # among the equally good ones the one with the most room: the cut lies in the wall or tunnel between two areas
        i = max(np.flatnonzero(bad <= least), key=lambda k: gap[k])
        score = (least + (0.002 * len(o) if axis == 2 else 0), -gap[i])
        if best is None or score < best[0]:
            best = score, axis, round(float(x[i] + x[i + 1]) / 2 / 8) * 8.0
    if best is None or best[0][0] >= wrong:
        return [(low, high, main)]
    _, axis, at = best
    side = points[:, axis] <= at
    if side.all() or not side.any():
        return [(low, high, main)]
    a, b = list(high), list(low)
    a[axis] = b[axis] = at
    return divide(points[side], owner[side], count, low, a, depth + 1) + divide(points[~side], owner[~side], count, b, high, depth + 1)


def tidy(boxes, points, owner):
    """Boxes no larger than the places in them, and as few as possible. What lies between belongs to the nearest"""
    kept = []
    for lo, hi, a in boxes:
        p = points[(owner == a) & (points >= lo).all(1) & (points <= hi).all(1)]
        if len(p) > max(12, 0.004 * (owner == a).sum()):
            kept.append([np.maximum(np.floor((p.min(0) - (64, 64, 128)) / 8) * 8, lo), np.minimum(np.ceil((p.max(0) + (64, 64, 256)) / 8) * 8, hi), a])
    size = lambda b: float(np.prod(b[1] - b[0]))
    while True:
        best = None
        for i in range(len(kept)):
            for j in range(i + 1, len(kept)):
                if kept[i][2] != kept[j][2]:
                    continue
                a = kept[i][2]
                u = [np.minimum(kept[i][0], kept[j][0]), np.maximum(kept[i][1], kept[j][1]), a]
                foreign = ((points >= u[0]) & (points <= u[1])).all(1) & (owner != a)
                over = any(b[2] != a and (np.minimum(u[1], b[1]) - np.maximum(u[0], b[0]) > 0).all() for b in kept)
                if over or foreign.any():
                    continue
                extra = size(u) - size(kept[i]) - size(kept[j])
                if best is None or extra < best[0]:
                    best = extra, i, j, u
        if best is None:
            return [(lo.tolist(), hi.tolist(), a) for lo, hi, a in kept]
        _, i, j, u = best
        kept[i] = u
        del kept[j]


def place(p, boxes):
    """The area whose box is nearest: as the renderer does it"""
    d = []
    for lo, hi, _ in boxes:
        o = np.maximum(np.array(lo) - p, p - np.array(hi))
        inside = o.max(1)
        d.append(np.where(inside > 0, np.linalg.norm(np.maximum(o, 0), axis=1), inside))
    return np.array([b[2] for b in boxes])[np.argmin(d, axis=0)]


def links(m, facts):
    """The passages between areas: the converter makes a trigger at each old level change. Weather mixes only near them"""
    found = []
    area = {a.get('map', n): n for n, a in m.layout['areas'].items()}
    for e in facts:
        k = e.get('keys') or {}
        if k.get('classname') == 'trigger_weather' and not k.get('targetname') and e.get('v') and area.get(k.get('weather'), e['root']) != e['root']:
            v = np.array(e['v'], float).reshape(-1, 3)
            found.append({'a': e['root'], 'b': area[k['weather']], 'at': ((v.min(0) + v.max(0)) / 2).round().tolist()})
    return found


def zones(m):
    own = m.source / 'zones.json'
    facts = json.loads((m.out / 'facts.json').read_text(encoding='utf-8'))
    if own.exists():
        return {'links': links(m, facts), **json.loads(own.read_text(encoding='utf-8'))}
    areas = list(m.layout['areas'])
    of = {n: a.get('map', n) for n, a in m.layout['areas'].items()}
    points, owner = floors(facts, areas)
    light, sky = suns([of[n] for n in areas])
    boxes = tidy(divide(points, owner, len(areas), [-FAR] * 3, [FAR] * 3), points, owner)
    right = int((place(points, boxes) == owner).sum())
    print(f'weather zones: {len(boxes)} boxes for {len(areas)} areas, {100 * right / len(points):.1f} % of the floors in the right one')
    return {'version': 1, 'links': links(m, facts), 'zones': [{'name': n, 'weather': of[n], 'sky': sky[of[n]], 'blend': 768, **({'sun': light[of[n]]} if of[n] in light else {}),
                                     'boxes': [{'min': lo, 'max': hi} for lo, hi, a in boxes if areas[a] == n]} for n in areas]}


def write(m):
    (m.out / 'zones.json').write_text(json.dumps(zones(m), indent=1), encoding='utf-8')
    # the converter makes a trigger at each old level change. The zones do that work now
    file = m.out / 'world.glb'
    data = file.read_bytes()
    size = int.from_bytes(data[12:16], 'little')
    g = json.loads(data[20:20 + size])
    gone = {i for i, n in enumerate(g['nodes']) if n.get('extras', {}).get('classname') == 'trigger_weather' and not n['extras'].get('targetname')}
    if gone:
        for part in (*g['nodes'], *g['scenes']):
            for k in ('children', 'nodes'):
                if k in part:
                    part[k] = [i for i in part[k] if i not in gone]
                    if not part[k] and k == 'children':
                        del part[k]
        text = json.dumps(g, separators=(',', ':')).encode()
        text += b' ' * (-len(text) % 4)
        rest = data[20 + size:]
        file.write_bytes(data[:8] + (20 + len(text) + len(rest)).to_bytes(4, 'little') + len(text).to_bytes(4, 'little') + data[16:20] + text + rest)
        print(f'{len(gone)} weather triggers taken out')


if __name__ == '__main__':
    z = zones(mega.Map(sys.argv[1]))
    for a in z['zones']:
        print(a['name'], a.get('sun'), [[[round(v) for v in b[k]] for k in ('min', 'max')] for b in a['boxes']])
