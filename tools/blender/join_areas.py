"""Makes one map of a project in which the original maps lie apart. Started by tools/blender_map.py join:

blender -b apart.blend -P join_areas.py -- layout.json folder-of-the-bsp-files joined.blend dump.json

Order: put every area in its place, cut what exists twice, close the gaps, remove entities that exist twice, then the script
of the layout ("extra") for everything built by hand. The layout is described in docs/joining-maps.md.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import areas as lib
from areas import *

layout_file, lib.MAPS, target, dump_file = sys.argv[sys.argv.index('--') + 1:]
layout = json.load(open(layout_file, encoding='utf-8'))
where = layout['areas']
start()


def names():
    """name: how often it exists. And who asks for which name"""
    have, asks = {}, []
    for o in OB:
        keys = {k: str(v) for k, v in o.items() if isinstance(v, (str, int, float))}
        if keys.get('targetname'): have[keys['targetname']] = have.get(keys['targetname'], 0) + 1
        for k, v in keys.items():
            if k not in ('targetname', 'classname', 'model', 'gate', 'to', 'about', 'globalname') and v: asks.append((o, k, v))
            if keys.get('classname') == 'multi_manager': asks.append((o, k, k.split('#')[0]))
    return have, asks


for name, a in where.items():
    lib.AT[name] = (a.get('map', name), np.array(a['offset'], float))
    if name in OB: place(OB[name], a['offset'])
for name, move in layout.get('move', {}).items():         # objects outside of the areas, for example a lake: by how much
    OB[name].matrix_world.translation += Vector(B(np.array(move, float)))
bpy.context.view_layer.update()
before, _ = names()

A = {n: Area(n) for n in where if n + ' walls' in OB}
for n, a in A.items():
    for box in where[n].get('gives', ()):
        lo = [-INF if v is None else v for v in box[0]]; hi = [INF if v is None else v for v in box[1]]
        a.give(lo, hi, box[2] if len(box) > 2 else False)
    if a.gone: a.cut()
    else: a.kept = list(a.all)
say('cut', {n: (len(a.all), len(a.kept)) for n, a in A.items()})
close(list(A.values()), lib.SIZE)
for a in A.values():
    if a.gone: a.store()          # the others stay as they are

# barriers that nobody sees
for n, a in A.items():
    o = OB.get(n + ' invisible walls')
    if o:
        q = read(o); k = q
        for lo, hi, _ in a.gone: k = [r for x in k for r in without(x, (lo, hi))]
        if len(q) != len(k): say('barriers', n, len(q), '->', len(k))
        if len(q) != len(k): write(o, k)


open_sky(list(A.values()), {n: [([-INF if v is None else v for v in b[0]], [INF if v is None else v for v in b[1]]) for b in a.get('changed', ())] for n, a in where.items()})


# entities that are there twice
def box(o):
    if o.type == 'MESH' and len(o.data.vertices): v = verts(o); return v.min(0), v.max(0)
    p = G(np.array(o.matrix_world.translation)); return p, p


T = {}
for o in OB:
    r = root(o)
    if r in A and not o.name.endswith((' walls', ' sky')) and o.parent and not (o.type == 'EMPTY' and not o.get('classname')): T.setdefault(r, []).append((o, o.get('classname') or o.type, *box(o)))
keep, away, gone, alias = set(layout.get('keep', ())), set(layout.get('remove', ())), [], {}
for n, a in A.items():
    for o, c, lo, hi in T.get(n, ()):
        if o.name in keep or o.name in away or not a.lost([(lo + hi) / 2])[0]: continue
        twins = [x for k in A if k != n for x in T.get(k, ()) if x[1] == c and np.abs(x[2] - lo).max() < 14 and np.abs(x[3] - hi).max() < 14]
        if twins:
            gone.append(o)
            mine, other = o.get('targetname'), twins[0][0].get('targetname')
            if mine and other and mine != other: alias[mine] = other
        else: say('ONLY IN', n, c, o.name, o.get('targetname', ''), '->', o.get('target', ''), ((lo + hi) / 2).round().astype(int).tolist())
say('there twice, removed:', len(gone), sorted(o.name for o in gone))
for o in gone: OB.remove(o)
for n in away:
    if n in OB: OB.remove(OB[n])
# who asked for a removed one asks for its twin
have, asks = names()
for o, k, v in asks:
    if v in alias and v not in have:
        if k == v or k.split('#')[0] == v: t = o[k]; del o[k]; o[alias[v] + k[len(v):]] = t
        else: o[k] = alias[v]
        say('now asks for the twin:', o.name, k, v, '->', alias[v])

home = os.path.dirname(os.path.abspath(layout.get('part of') or layout_file))
extra = layout.get('extra')
if extra:
    file = os.path.join(home, extra)
    exec(compile(open(file, encoding='utf-8').read(), file, 'exec'), {**vars(lib), 'layout': layout, 'A': A, 'FOLDER': os.path.dirname(file)})
    bpy.context.view_layer.update()

# the trees: tools/trees.py wrote down what the renderer grew. It draws these now, and the old entities are not needed
import kit, checks
grown = os.path.join(home, 'trees.json')
if os.path.exists(grown): kit.old_trees(json.load(open(grown, encoding='utf-8')), A)

# new places: each is a script that uses the kit
kit.LIBRARIES[:] = [f for f in os.environ.get('KIT_LIBRARIES', '').split(os.pathsep) if f]
kit.NOW.update(folder=home, library=[d for d in os.environ.get('KIT_THINGS', '').split(os.pathsep) if d])
lib.SIZE.update(sizes())
old = {o.name for o in OB}
for p in layout.get('places', ()):
    file = os.path.join(home, p['file'])
    kit.fetch(open(file, encoding='utf-8').read(), home)
    exec(compile(open(file, encoding='utf-8').read(), file, 'exec'), {**vars(kit), 'layout': layout, 'A': A, 'FOLDER': home, '__name__': p['file']})
    bpy.context.view_layer.update()
for o in OB:
    if o.name not in old: o['_made'] = 1
separate()
bpy.context.view_layer.update()
made = {o.name for o in OB if '_made' in o}
for n in made: del OB[n]['_made']
if made: checks.Checks(made, kit.NOW['ways'], kit.NOW['eyes'], kit.NOW['fine']).run()
furniture()
bpy.context.view_layer.update()

have, asks = names()
for o, k, v in asks:
    if v in before and v not in have: say('NOBODY HAS THE NAME', v, 'that', o.name, 'asks for with', k)
bpy.ops.wm.save_as_mainfile(filepath=target, compress=True)
json.dump(dump({*where, *layout.get('move', ())}), open(dump_file, 'w')); say('saved')
