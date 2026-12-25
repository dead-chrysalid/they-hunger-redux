"""The mega maps together with the original maps that are left: do the level changes arrive in the right place, and do
saved games survive it?

    python tools/worlds.py finale valley ...     (without arguments: every map in work/maps with a layout)

    python tools/worlds.py --play                (work/whole-try: a game folder with all of them, in which a new game goes through them)
    python tools/worlds.py --play NAME [map ...] (the same as work/NAME, with these big maps)

Each change is walked into in a game folder of its own: from the original into the big map, saved there, loaded again, and back.
MEGA_CODE=<worktree> uses the build of that worktree.
"""
import json
import os
import re
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mega as M                # noqa: E402
import regress as R             # noqa: E402

TOOL = M.BM.converter()
OUT = R.ROOT / 'work/maps/worlds'


def big():
    """name of each mega map -> its original maps"""
    found = {}
    for f in sorted(M.BM.PROJECTS.glob('*/layout.json')):
        m = M.Map(f.parent.name)
        if (m.out / 'world.glb').exists():
            found[m.name] = m
    # copies in which only one place was worked on
    found = {n: m for n, m in found.items() if n not in ('ep1start', 'ep1swamp', 'swampquick', 'firetest')}
    # a small one that became part of a bigger one
    return {n: m for n, m in found.items() if not any(set(m.layout['maps']) < set(o.layout['maps']) for o in found.values())}


def original(name):
    """level changes [(to, landmark, middle of the trigger)] and landmarks of an original map"""
    b = TOOL.Bsp(M.RUNTIME / f'HungerRedux/maps/{name}.bsp')
    marks, ways = {}, []
    for e in map(dict, b.entities):
        if e.get('classname') == 'info_landmark':
            marks[e['targetname'].lower()] = np.array(TOOL.numbers(e['origin']))
        if e.get('classname') == 'trigger_changelevel':
            k = int(e['model'][1:])
            low, high = (np.array(b.models[k][x][:3], float) for x in ('mins', 'maxs'))
            ways.append((e['map'].lower(), e.get('landmark', '').lower(), (low + high) / 2, int(e.get('spawnflags') or 0)))
    return ways, marks


def as_ever(mark, way):
    """Level changes that never worked: without a landmark, or into the void. Nobody can get to them in the game"""
    marks = original(way[0])[1]
    if way[1] not in marks:
        return 'no landmark there'
    if mark is not None:            # where the landmark is in the map that runs
        tree = TOOL.Tree(TOOL.Bsp(M.RUNTIME / f'HungerRedux/maps/{way[0]}.bsp'), 0)
        at = way[2] - mark + marks[way[1]]
        around = at + np.array([[x, y, z] for x in (-16, 0, 16) for y in (-16, 0, 16) for z in (0, 24)])
        if (tree.contents(around) == TOOL.SOLID).all():
            return 'leads into the void'


def joined(m):
    ways, marks = [], {}
    for e in json.loads((m.out / 'facts.json').read_text()):
        k = e['keys']
        if k.get('classname') == 'info_landmark':
            marks[k['targetname'].lower()] = np.array(e['at'])
        if k.get('classname') == 'trigger_changelevel':
            v = np.array(e['v'])
            ways.append((k['map'].lower(), k.get('landmark', '').lower(), (v.min(0) + v.max(0)) / 2, int(k.get('spawnflags') or 0)))
    return ways, marks


def folder(name, maps, worlds):
    code = os.environ.get('MEGA_CODE')
    programs = R.binaries(M.RUNTIME, False)
    sys.path.insert(0, str(M.HERE / 'scenes'))
    import stage
    if code:
        programs = stage.programs(M.RUNTIME, Path(code))
    data = R.SANDBOX / name / 'rt/data'
    if data.exists() and not R.is_link(data):
        M.clear(data)
    b = R.sandbox(name, M.RUNTIME, programs)
    # the settings of all big maps on top of the game's
    own = OUT / f'data-{name}'
    shutil.rmtree(own, ignore_errors=True)
    own.mkdir(parents=True)
    for m in maps:
        if (m.out / 'data').exists():
            shutil.copytree(m.out / 'data', own, dirs_exist_ok=True)
    if R.is_link(data):
        os.rmdir(data)
    stage.overlay(M.RUNTIME / 'rt/data', own, data)
    for m in maps:
        f = b / 'HungerRedux/maps' / m.name
        (f / 'source').mkdir(parents=True, exist_ok=True)
        for x in ('world.glb', 'source/base.glb'):
            R.refresh(m.out / 'world.glb', f / x)
        zones = [{'name': n, 'file': 'base.glb', 'root': n, 'offset': [0, 0, 0]} for n in m.layout['areas']]
        (f / 'source/map.json').write_text(json.dumps({'format': 1, 'zones': zones, 'ways': [], 'patches': []}))
        if (m.source / 'script.lua').exists():
            shutil.copy2(m.source / 'script.lua', f / 'script.lua')
    (b / 'HungerRedux/maps/worlds.txt').write_text(''.join(f'{k} {v}\n' for k, v in worlds.items()))
    info = b / 'HungerRedux/gameinfo.txt'
    info.write_text(re.sub(r'max_edicts\s+\d+', 'max_edicts\t8192', info.read_text()))
    return b


def change(a, z, worlds, maps):
    """a = (map that runs, way, landmark there), z = (map to arrive in, landmark there). Returns a line and whether it is right"""
    start, (to, mark, middle, _), here = a
    there, arrive = z
    name = f'worlds-{start}-{mark}'
    b = folder(name, [maps[n] for n in {start, there} if n in maps], worlds)
    want = middle - here + arrive
    x, y, z_ = middle
    lines = [*R.SETUP, 'rt_lightmap_samples 16', 'volume 0', 'MP3Volume 0', 'hud_draw 0', f'map {start}', f'@waitmap {start}', 'notarget', 'god', '@wait 60',
             'give weapon_357', '@wait 10', f'test_place {x:g} {y:g} {z_:g} 0', f'@waitmap {there}', '@wait 30', 'test_state arrived', '@wait 5', 'save worlds', '@wait 30',
             'load worlds', f'@waitmap {there}', '@wait 40', 'test_state loaded', '@wait 10', 'quit']
    (b / 'script.txt').write_text('\n'.join(lines) + '\n')
    (b / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(b / "script.txt").as_posix()}"\n')
    text, end = R.launch(b, ['-windowed', '-width', '640', '-height', '360', '-dev', '1', '-log', '+exec', 'regress.cfg'], 110)
    text = re.sub(r'\^\d', '', text)
    (OUT / f'{name}.log').write_text('\n'.join(l for l in text.splitlines() if not re.match(r'TEST \S+ \S+ count', l)), encoding='utf-8')
    at = {k: np.array([float(v) for v in p.split()[:3]]) for k, p in re.findall(r'TEST (arrived|loaded) .*?player at (\S+ \S+ \S+)', text)}
    off = {k: round(float(np.linalg.norm(p - want))) for k, p in at.items()}
    wrong = sorted({l[:160] for l in text.splitlines() if re.search(r'Host_Error|Sys_Error|script error|corrupt|overflow|too many', l, re.I)})
    good = end == 'ok' and len(off) == 2 and max(off.values()) < 140 and not wrong
    return f'{start} -> {there} at {mark}: {end}, off by {off} {wrong or ""}', good


def main():
    if sys.argv[1:2] == ['--play']:
        maps = {n: m for n, m in big().items() if len(sys.argv) < 4 or n in sys.argv[3:]}
        M.game_folder(list(maps.values()), sys.argv[2] if len(sys.argv) > 2 else 'whole-try', None, {o: n for n, m in maps.items() for o in m.layout['maps']})
        return 0
    maps = {n: m for n, m in big().items() if len(sys.argv) < 2 or n in sys.argv[1:]}
    worlds = {o: n for n, m in maps.items() for o in m.layout['maps']}
    OUT.mkdir(parents=True, exist_ok=True)
    places = {n: joined(m) for n, m in maps.items()}
    left = [f.stem.lower() for f in (M.RUNTIME / 'HungerRedux/maps').glob('they*.bsp') if f.stem.lower() not in worlds]
    old = {}
    for n in left:
        try:
            old[n] = original(n)
        except Exception as e:              # not a map of the game
            print('skipped', n, repr(e)[:80])
    everything, jobs = {**old, **places}, []
    for start, (ways, marks) in everything.items():
        seen = set()
        for way in ways:
            to = worlds.get(way[0], way[0])
            if start not in places and to not in places or (to, way[1]) in seen:
                continue
            seen.add((to, way[1]))
            nowhere = as_ever(marks.get(way[1]), way)
            if nowhere:
                jobs.append(lambda s=start, t=to, w=way, n=nowhere: (f'{s} -> {t} at {w[1]}: {n}, as in the original', True))
            elif to not in everything or way[1] not in marks or way[1] not in everything[to][1]:
                jobs.append(lambda s=start, t=to, w=way: (f'{s} -> {t} at {w[1]}: no landmark on one of the sides', False))
            else:
                jobs.append(lambda a=(start, way, marks[way[1]]), z=(to, everything[to][1][way[1]]): change(a, z, worlds, maps))
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(lambda j: j(), jobs))
    for line, good in results:
        print('ok ' if good else 'BAD', line)
    return 0 if all(g for _, g in results) else 1


if __name__ == '__main__':
    sys.exit(main())
