"""Where the ride ends: puts the big map that begins in the river next to the ride, so that one leads into the other.

    python river.py SCENE_FOLDER MAP [world.glb]        the map (built and baked with tools/mega.py), what floats in the water, the weather
    python river.py SCENE_FOLDER ride --bake            baked light and visibility of the ride, some minutes
    python river.py SCENE_FOLDER MAP --play FOLDER      a game folder where a new game starts with the ride, with the player's settings

MAP is a layout of mega.py that has the maps from they2 on (ep1start). Its gorge is made by start.py in the folder of the layout.
"""
import json
import re
import shutil
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
import mega as M                # noqa: E402
import stage                    # noqa: E402
import regress as R             # noqa: E402
from kit import Model, draw, grid, noise, turned           # noqa: E402
from kit import rg              # noqa: E402

V = lambda *a: np.array(a, float)           # noqa: E731
# the gorge is all that is left of they2 above ground
WEATHER = {'weather': 'thunderstorm', 'adjust': {'fogDensity': [2.4], 'fogSkyLight': [10], 'fogAmbient': [.2, .22, .27], 'sunStrength': [2], 'lightning': [.1], 'rain': [1], 'rainBrightness': [1.6], 'rainWetness': [.16],
                                                 'skyIntensity': [1]}}


def flotsam(scene):
    """choices of "what": a board, the driver's hat, nothing at all, for a seat that nobody sees, foam, and a lit window"""
    m = Model()
    im, pen = draw((64, 32), (62, 48, 34), 3, 9)
    for y in (5, 13, 22, 27):
        pen.line([(0, y), (64, y + 1)], fill=(38, 29, 21))
    m.material('board', im, roughnessDefault=.8)
    m.material('felt', draw(32, (104, 82, 52), 4, 9)[0], roughnessDefault=.95)
    m.material('band', draw(16, (18, 15, 14), 5, 3)[0], roughnessDefault=.9)
    m.block((-34, -5, -1.4), (30, 5, 1.2), 'board', 32, group=('what', 0))
    m.tris([[(30, -5, 1.2), (41, -2, .4), (30, 1, 1.2)], [(30, 1, -1.4), (41, -2, .4), (30, -5, -1.4)]], np.zeros((2, 3, 2)), 'board', group=('what', 0))
    m.add(turned([(0, 0), (0, 7.4), (.7, 7.6), (.9, 4.2)], V(0, 0, 0), (0, 0, 1), 8), 'felt', scale=16, group=('what', 1))
    m.add(turned([(.8, 4.3), (2.2, 4.2)], V(0, 0, 0), (0, 0, 1), 8), 'band', scale=16, away=V(0, 0, 1.5), group=('what', 1))
    m.add(turned([(2.2, 4.1), (5.4, 3.5), (4.7, 0)], V(0, 0, 0), (0, 0, 1), 8), 'felt', scale=16, away=V(0, 0, 2), group=('what', 1))
    m.tris([[(0, 0, 0), (.02, 0, 0), (0, .02, 0)]], np.zeros((1, 3, 2)), 'felt', group=('what', 2))
    for k in range(3):                          # foam where the water comes down
        q, n = np.random.default_rng(40 + k), 64
        y, x = np.mgrid[:n, :n] / n * 2 - 1
        a = np.zeros((n, n, 4)) + (150, 160, 166, 0)
        a[..., 3] = 255 * (noise(n, 9, 50 + k, .8) + .22 * q.random((n, n)) > .5 + .34 * np.hypot(x, y) ** 2)
        m.material(f'foam{k}', a.astype(np.uint8), roughnessDefault=.8, emissiveMult=.01)
        m.add(grid([[(80, -84, 0), (80, 84, 0)], [(-50, -84, 0), (-50, 84, 0)]]), f'foam{k}', uv=(0, 0, 1, 1), toward=(0, 0, 1), group=('what', 3 + k))
    # the lit window of the sluice house: empty, somebody in it, and with a hand on the lever. Only an outline against the light, part of the picture
    for k in range(3):
        im, pen = draw((64, 96), (255, 186, 92), 6, 12)
        dark = (5, 4, 4)
        if k:
            pen.polygon([(26, 30), (28, 22), (34, 19), (40, 22), (41, 30), (37, 36), (30, 36)], fill=dark)                          # the head, bent to one side
            pen.polygon([(31, 34), (38, 34), (48, 42), (51, 60), (47, 96), (20, 96), (18, 62), (19, 45)], fill=dark)
            pen.polygon([(48, 42), (55, 60), (54, 84), (50, 84), (48, 60)], fill=dark)                                              # an arm that hangs
            pen.polygon([(20, 45), (14, 60), (15, 86), (19, 86), (20, 62)] if k == 1 else [(20, 44), (8, 38), (2, 24), (6, 22), (13, 33), (24, 40)], fill=dark)
        if k == 2:
            pen.line([(3, 26), (9, 14)], fill=dark, width=3)
        pen.rectangle([0, 0, 63, 95], outline=(60, 38, 20), width=3)
        pen.line([(32, 0), (32, 96)], fill=(50, 32, 18), width=2)
        pen.line([(0, 36), (64, 36)], fill=(50, 32, 18), width=2)
        m.material(f'window{k}', im, emissiveMult=.55, roughnessDefault=.9)
        m.add(grid([[(0, -16, 48), (0, 16, 48)], [(0, -16, 0), (0, 16, 0)]]), f'window{k}', uv=(0, 0, 1, 1), toward=(1, 0, 0), group=('what', 6 + k))
    r = rg.Rig()
    r.add('root', None, V(0, 0, 0), basis=np.eye(3))
    m.export(scene / 'HungerRedux/models/ride/flotsam.glb', 'flotsam', r, [rg.Clip('idle', [r.bind_local()] * 2, 10, True)])
    return m.rules('models/ride/flotsam')


def falling(scene):
    """The water that comes through the sluice: two sheets of foam that slide down behind the gate, one picture each time around"""
    m, r = Model(), np.random.default_rng(12)
    for name, count, holes in (('thick', 190, .0), ('thin', 95, 1.)):
        a = np.zeros((128, 64, 4)) + (52, 62, 68, 0 if holes else 255)
        for _ in range(count):
            x, y, w, h, c = r.integers(64), r.integers(128), r.integers(1, 4), r.integers(14, 60), r.integers(80, 200)
            for k in range(h):
                a[(y + k) % 128, [(x + i) % 64 for i in range(w)]] = (c * .93, c * .98, c, 255)
        m.material(name, a.astype(np.uint8), roughnessDefault=.75, emissiveMult=.012)
    for x, name in ((0, 'thick'), (5, 'thin')):
        m.add(grid([[(x, -46, 134), (x, 46, 134)], [(x, -46, -210), (x, 46, -210)]]), name, uv=(0, 0, 92 / 32, 344 / 64), toward=(1, 0, 0), joint='slide')
    g = rg.Rig()
    g.add('root', None, V(0, 0, 0), basis=np.eye(3))
    g.add('slide', 'root', V(0, 0, 0), basis=np.eye(3))
    frames = []
    for i in range(7):
        k = [np.array(b) for b in g.bind_local()]
        k[1][2, 3] -= 64 * i / 6
        frames.append(k)
    m.export(scene / 'HungerRedux/models/ride/fall.glb', 'fall', g, [rg.Clip('fall', frames, 30, True)])
    return m.rules('models/ride/fall')


def add(scene, name, world=None):
    m = M.Map(name)
    data = scene / 'rt/data'
    looks = json.loads((data / 'textures.json').read_text())
    looks['array'] = [e for e in looks['array'] if not e['textureName'].startswith(('#models/ride/flotsam', '#models/ride/fall'))] + flotsam(scene) + falling(scene)
    (data / 'textures.json').write_text(json.dumps(looks, indent=1))
    weather = json.loads((data / 'weather.json').read_text())
    weather['maps']['they2'] = WEATHER
    (data / 'weather.json').write_text(json.dumps(weather, indent=1))
    # the map, as mega.game_folder does it
    folder, rt = scene / 'HungerRedux/maps' / name, scene / 'rt/scenes' / name
    for d in (folder, rt):
        if d.exists():
            M.clear(d)
    (folder / 'source').mkdir(parents=True)
    rt.mkdir(parents=True)
    quick, world = world is not None, Path(world) if world else m.out / 'world.glb'
    for f in ('world.glb', 'source/base.glb'):
        shutil.copy2(world, folder / f)
    zones = [{'name': n, 'file': 'base.glb', 'root': n, 'offset': [0, 0, 0]} for n in m.layout['areas'] if not quick or n in ('they2', 'they3')]
    (folder / 'source/map.json').write_text(json.dumps({'format': 1, 'zones': zones, 'ways': [], 'patches': []}, indent=1))
    shutil.copy2(m.source / 'script.lua', folder / 'script.lua')
    vis, light = m.out / 'baked/world.vis', m.out / f'baked/{name}.lightmap'
    if not quick and vis.exists() and vis.stat().st_mtime > world.stat().st_mtime:
        shutil.copy2(vis, folder / 'world.vis')
        shutil.copy2(light, rt)
    elif not quick:
        print('no baked light for this version of the map: mega.py bake', name)
    if (m.out / 'data').exists():
        shutil.copytree(m.out / 'data', scene / 'rt/nothing', dirs_exist_ok=True)           # goes over the links to rt/data
    # who asks for they2 gets this map
    names = [l.split() for l in (M.RUNTIME / 'HungerRedux/maps/worlds.txt').read_text().splitlines() if l.strip()]
    (scene / 'HungerRedux/maps/worlds.txt').write_text(''.join(f'{a} {name if a in m.layout["areas"] else b}\n' for a, b in names))
    print(name, 'is in', scene)


def bake(scene, name):
    # as mega.bake does it: one at a time, and only one other window next to it
    with R.window(1, 'bake'), R.window():
        box = stage.stage(M.RUNTIME, R.SANDBOX / f'{scene.name}-bake', scene, HERE.parents[1])
        made = {box / f'rt/scenes/{name}/{name}.lightmap': scene / f'rt/scenes/{name}', box / f'HungerRedux/maps/{name}/world.vis': scene / f'HungerRedux/maps/{name}'}
        for f in made:
            f.unlink(missing_ok=True)
        keep = [l.strip() for l in (M.RUNTIME / 'HungerRedux/rt.cfg').read_text(errors='replace').splitlines() if M.KEYS.match(l) and not l.startswith(('rt_lightmap_bake', 'rt_weather_zone'))]
        (box / 'script.txt').write_text('\n'.join([*R.SETUP, *keep, 'rt_lightmap_samples 512', 'volume 0', 'MP3Volume 0', f'map {name}', f'@waitmap {name}', '@wait 9999999']) + '\n')
        (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
        text, end = R.started_in(box, ['-windowed', '-width', '320', '-height', '180', '-dev', '1', '-log', '+exec', 'regress.cfg'], 1800, ('Lightmap bake finished', 'places of'))
    print(end, *[l for l in text.splitlines() if 'Lightmap bake' in l or 'places of' in l], sep='\n  ')
    if end == 'ok':
        for f, to in made.items():
            shutil.copy2(f, to)


def play(scene, folder):
    box = R.ROOT / 'work' / folder
    try:
        if (box / 'rt_bin/xash3d.exe').exists():
            open(box / 'rt_bin/xash3d.exe', 'r+b').close()
    except OSError:
        sys.exit(f'{box}: somebody plays there right now. Nothing changed')
    data = box / 'rt/data'
    if data.exists() and not R.is_link(data):
        M.clear(data)
    # who has played here keeps the settings: stage would take those of the live game
    kept = {f: f.read_bytes() for f in (box / 'HungerRedux').glob('*.cfg')}
    stage.stage(M.RUNTIME, box, scene, HERE.parents[1], True)
    for f, was in kept.items():
        f.write_bytes(was)
    info = box / 'HungerRedux/gameinfo.txt'
    text = re.sub(r'max_edicts\s+\d+', 'max_edicts\t8192', info.read_text())
    info.write_text(re.sub(r'startmap\s+"[^"]*"', 'startmap\t\t"ride"', text))
    (box / 'StartGame.cmd').write_text('@echo off\nrem The new beginning: a new game starts with the ride and leads into episode one.\ncd /d "%~dp0"\n"rt_bin\\xash3d.exe" -game HungerRedux -console -developer 1 %*\n')
    print(box / 'StartGame.cmd')


if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    if '--play' in sys.argv:
        play(Path(a[0]).resolve(), a[2])
    elif '--bake' in sys.argv:
        bake(Path(a[0]).resolve(), a[1])
    else:
        add(Path(a[0]).resolve(), a[1], a[2] if len(a) > 2 else None)
