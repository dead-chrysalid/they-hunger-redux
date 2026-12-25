"""Mega maps: several original maps become one, from a layout file. See docs/joining-maps.md.

    python tools/mega.py new finale they48 they49 ...     a layout: where each map lies, from the level changes
    python tools/mega.py build finale                     layout -> work/maps/finale: Blender project, world.glb, facts.json
    python tools/mega.py check finale                     walls and names, holes, what the originals had. Then all walks
    python tools/mega.py walks finale [name ...]          only the walks of the layout, with real key presses
    python tools/mega.py ladders finale                   climbs every ladder (part of check)
    python tools/mega.py see finale PICTURE x,y,z,yaw,pitch ...      photos of places, brightened, as work/maps/finale/PICTURE.png
    python tools/mega.py pairs finale they49 [12]         the same places in the original (left) and in the mega map (right)
    python tools/mega.py gates finale                     where the original level changes are, in both maps
    python tools/mega.py bake finale                      baked light and visibility, before play: some minutes
    python tools/mega.py quick finale they49 they50       only these areas and the new places in them, as work/maps/finalequick: in seconds
    python tools/mega.py open finalequick                 a hidden game that stays open for `look` (run it in the background)
    python tools/mega.py look finalequick PICTURE x,y,z,yaw,pitch ... [-- console commands]      photos from there of the newest build
    python tools/mega.py plan finale [they49 | name of a place] [x0,y0,x1,y1]       a floor plan with heights and what stands there, for a sketch
    python tools/mega.py nav finale                       where monsters can walk (world.nav), half a minute; bake does it, too
    python tools/mega.py play finale                      a game folder of its own, work/finale-try, to play it

The layout is .workspace/mapsrc/<name>/layout.json in the private content repository. What is made from it lies in work/maps/<name>.
At most three test windows of this tool run at the same time, whoever starts them.
"""
import argparse
import json
import os
import re
import shutil
import sys
import threading
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import blender_map as BM        # noqa: E402
import map_edits                # noqa: E402
import regress as R             # noqa: E402

RUNTIME = R.ROOT / R.STATE['runtime']
WINDOWS = 2
LINKS = threading.Lock()
if (HERE.parent / 'sdk/build/dlls/Release/einar_amd64.dll').exists():
    os.environ.setdefault('MEGA_CODE', str(HERE.parent))        # the build of this worktree. MEGA_CODE= (empty): the live game's
EXTRA = Path(os.environ.get('MEGA_EXTRA') or R.ROOT / 'work/maps/extra')       # layout of a game folder: what belongs to the maps and is not in the live game yet
KEYS = re.compile(r'rt_(hybrid|ao|sky_procedural|volume_ambient|lightstyle)')


class Map:
    def __init__(self, name):
        self.name, self.source, self.out = name, BM.PROJECTS / name, R.ROOT / 'work/maps' / name
        self.file = self.source / 'layout.json'
        if name.endswith('quick') and not self.file.exists():         # made by quick(): the layout is a part of another one
            self.source, self.file = BM.PROJECTS / name[:-5], self.out / 'layout.json'
        self.layout = json.loads(self.file.read_text(encoding='utf-8')) if self.file.exists() else None
        if self.out.exists() or self.layout:
            self.out.mkdir(parents=True, exist_ok=True)

    def maps(self):
        return self.layout['maps']


# --- making it ----------------------------------------------------------------------------------------------------------

def new(m, maps):
    if m.file.exists():
        raise SystemExit(f'{m.file} exists')
    tool = BM.converter()
    j = tool.Joiner(RUNTIME, maps, tool.Wads([RUNTIME / 'HungerRedux', RUNTIME / 'valve']), apart=True)
    j.place()
    areas = {p.map: {'offset': [round(float(v), 2) for v in p.offset], 'gives': []} for p in sorted(j.parts, key=lambda p: maps.index(p.map))}
    m.source.mkdir(parents=True, exist_ok=True)
    m.file.write_text(json.dumps({'maps': maps, 'areas': areas, 'move': {}, 'keep': [], 'remove': [], 'walks': {}}, indent=1), encoding='utf-8')
    print(m.file)
    print('\n'.join(f'  {n} {a["offset"]}' for n, a in areas.items()))


def build(m):
    started = time.time()
    m.out.mkdir(parents=True, exist_ok=True)
    apart = m.source / 'apart.blend'            # a project that somebody has worked in
    if not apart.exists():
        apart = m.out / 'apart.blend'
        stamp = m.out / 'apart.txt'
        made_of = ' '.join(m.maps()) + ' ' + ' '.join(str((HERE / f).stat().st_mtime_ns) for f in ('bsp-to-glb.py', 'blender/build_project.py'))
        if not apart.exists() or not stamp.exists() or stamp.read_text() != made_of:
            j, facts = BM.build(RUNTIME, m.maps(), apart)
            stamp.write_text(made_of)
            print('apart:', facts, *(f'\n  {w}' for w in j.warnings))
    import assets
    os.environ['KIT_LIBRARIES'] = os.pathsep.join(str(f) for f in sorted((R.ROOT / 'work/maps').glob('*/joined.blend'), key=lambda f: -f.stat().st_size) if f.parent != m.out)
    os.environ['KIT_THINGS'] = str(assets.LIBRARY)
    text = BM.run('join_areas.py', m.file, RUNTIME / 'HungerRedux/maps', m.out / 'joined.blend', m.out / 'facts.json', project=apart)
    print('\n'.join(l[2:] for l in text.splitlines() if l.startswith('L ')))
    BM.export(m.out / 'joined.blend', m.out / 'world.glb')
    surfaces(m)
    import weather_zones
    weather_zones.write(m)
    print(f'{m.out / "world.glb"}: {(m.out / "world.glb").stat().st_size / 1e6:.1f} MB, {time.time() - started:.0f} s')


def quick(m, areas):
    """A few areas of a map with the new places in them, to try things: a build takes seconds instead of minutes"""
    q = Map(m.name + 'quick')
    q.out.mkdir(parents=True, exist_ok=True)
    if not areas and q.layout:
        areas = list(q.layout['areas'])
    wrong = [a for a in areas if a not in m.layout['areas']]
    if wrong or not areas:
        raise SystemExit(f'areas of {m.name}: {", ".join(m.layout["areas"])}')
    keep = {n: a for n, a in m.layout['areas'].items() if n in areas}
    q.layout = {**m.layout, 'maps': sorted({a.get('map', n) for n, a in keep.items()}, key=m.layout['maps'].index), 'areas': keep, 'move': {}, 'extra': None, 'part of': str(m.file),
                'places': [p for p in m.layout.get('places', ()) if set(p['areas']) <= set(areas) and p.get('quick', True)]}
    q.file.write_text(json.dumps(q.layout, indent=1), encoding='utf-8')
    print('new places in it:', ', '.join(p['file'] for p in q.layout['places']) or 'none')
    build(q)


def loose(text):
    """JSON as the renderer reads it: with comments and missing or extra commas"""
    text = re.sub(r'//[^\n"]*$', '', text.lstrip('\ufeff'), flags=re.M)
    text = re.sub(r'("|\d|\]|true|false)(\s+)(")', r'\1,\2\3', re.sub(r'\}(\s*)\{', r'},\1{', text))
    return json.loads(re.sub(r',(\s*[\]}])', r'\1', text))


def surfaces(m):
    """The settings of textures that only some of the maps have (rt/data/scenes/<map>/textures.json), put together. When the maps do not
    agree, the areas get materials of their own, "name@area": the same texture for the game, but not for the renderer.
    A layout can have its own textures.json: what is in there holds for all areas"""
    def entries(f):
        found = {}
        for e in loose(f.read_text(encoding='utf-8-sig'))['array'] if f.exists() else ():
            name = e['textureName'].lower() if e['textureName'].startswith('#maps/') else e['textureName']
            found.setdefault(name, {**e, 'textureName': name})
        return found
    asked = {n: entries(RUNTIME / f'rt/data/scenes/{a.get("map", n)}/textures.json') for n, a in m.layout['areas'].items()}
    own = entries(m.source / 'textures.json')
    file = m.out / 'world.glb'
    data = file.read_bytes()
    size = int.from_bytes(data[12:16], 'little')
    g = json.loads(data[20:20 + size])
    # which area shows which material
    parts, users = {}, {}
    def walk(n, area):
        node = g['nodes'][n]
        if 'mesh' in node:
            parts.setdefault(area, set()).add(node['mesh'])
            for p in g['meshes'][node['mesh']]['primitives']:
                if 'material' in p:
                    users.setdefault(plain(p['material']), set()).add(area)
        for c in node.get('children', ()):
            walk(c, area)
    def plain(material):
        return '#maps/' + re.sub(r'\.\d{3}$', '', g['materials'][material].get('name', '').lower()) + '.mip'
    for r in g['scenes'][0]['nodes']:
        walk(r, g['nodes'][r].get('name'))
    found, labels = {}, {}
    for name in sorted({x for e in asked.values() for x in e}):
        groups = {}
        for area in m.layout['areas']:
            if area in users.get(name, ()) or name not in users:
                groups.setdefault(json.dumps(asked[area].get(name), sort_keys=True), []).append(area)
        if name in own:
            continue
        settings = [k for k in groups if k != 'null']
        if name not in users or len(groups) == 1:           # nobody shows it: animated frames, things that monsters carry
            if settings:
                found[name] = json.loads(settings[0])
            continue
        # those without a setting keep the name, or else the most
        stay = 'null' if 'null' in groups else max(groups, key=lambda k: len(groups[k]))
        if stay != 'null':
            found[name] = json.loads(stay)
        for k, areas in groups.items():
            if k != stay:
                label = areas[0]
                found[name.replace('.mip', f'@{label}.mip')] = {**json.loads(k), 'textureName': name.replace('.mip', f'@{label}.mip')}
                labels.update({(area, name): label for area in areas})
    found.update(own)
    copies, first = {}, {}
    for area, meshes in parts.items():
        for number in meshes:
            if first.setdefault(number, area) != area and any((a, plain(p['material'])) in labels for a in (area, first[number]) for p in g['meshes'][number]['primitives'] if 'material' in p):
                raise SystemExit(f'{area} and {first[number]} share the mesh {g["meshes"][number].get("name")}: make it a copy')
            for p in g['meshes'][number]['primitives'] if first[number] == area else ():
                label = labels.get((area, plain(p['material']))) if 'material' in p else None
                if label:
                    key = p['material'], label
                    if key not in copies:
                        old = g['materials'][p['material']]
                        copies[key] = len(g['materials'])
                        g['materials'].append({**old, 'name': re.sub(r'\.\d{3}$', '', old['name']) + '@' + label})
                    p['material'] = copies[key]
    if copies:
        text = json.dumps(g, separators=(',', ':')).encode()
        text += b' ' * (-len(text) % 4)
        rest = data[20 + size:]
        file.write_bytes(data[:8] + (20 + len(text) + len(rest)).to_bytes(4, 'little') + len(text).to_bytes(4, 'little') + data[16:20] + text + rest)
    print('textures with settings of their own:', ', '.join(sorted(k[6:-4] for k in found if '@' in k)) or 'none')
    folder = m.out / 'data/scenes' / m.name
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'textures.json').write_text(json.dumps({'version': 0, 'array': [found[k] for k in sorted(found)]}, indent=1), encoding='utf-8')


def clear(folder):
    """Removes links, files and then the empty folders. Never what a link points to"""
    for f in folder.iterdir():
        if R.is_link(f):
            os.rmdir(f)
        elif f.is_dir():
            clear(f)
        else:
            f.unlink()
    os.rmdir(folder)


def tidy(hours=1):
    """Test folders of joined maps take half a gigabyte each. Those that nobody used for some hours go"""
    names = tuple(f'{d.name}-' for d in BM.PROJECTS.iterdir() if d.is_dir()) + ('scenes-', 'worlds-')
    for box in R.SANDBOX.iterdir():
        used = box / 'output.txt'
        if box.name.startswith(names) and used.exists() and time.time() - used.stat().st_mtime > hours * 3600:
            try:
                clear(box)
            except OSError:
                pass        # in use after all


def data_of(m, data):
    """rt/data of a test folder: that of the game as links, and what belongs to this map"""
    sys.path.insert(0, str(HERE / 'scenes'))
    import stage
    if R.is_link(data):
        os.rmdir(data)
    (m.out / 'data').mkdir(exist_ok=True)
    stage.overlay(RUNTIME / 'rt/data', m.out / 'data', data)
    for f in (EXTRA / 'rt/data').glob('*.json'):
        both = stage.merged(f.name, json.loads((data / f.name).read_text(encoding='utf-8-sig')), json.loads(f.read_text(encoding='utf-8')))
        (data / f.name).write_text(json.dumps(both, indent=2), encoding='utf-8')


# --- the game ---------------------------------------------------------------------------------------------------------

def files_of_map(m, folder):
    """the newest build of a map into its folder of a game"""
    # the camera of an opening would hold the player
    data = (m.out / 'world.glb').read_bytes().replace(b'trigger_camera', b'info_nothing_x')
    for f in ('world.glb', 'source/base.glb'):
        if not (folder / f).exists() or (folder / f).read_bytes() != data:
            (folder / f).write_bytes(data)
    map_edits.install(folder, m)
    if (m.source / 'script.lua').exists() and not m.layout.get('part of'):          # a part has no story
        shutil.copy2(m.source / 'script.lua', folder / 'script.lua')


def prepare(m, box, original=None, enemies=False):
    """a test folder with the map. Returns it and the first lines of a script"""
    tidy()
    if shutil.disk_usage(R.ROOT).free < 15e9:
        raise SystemExit('Less than 15 GB are free on the disk. Remove old folders of your map in work/regress with mega.clear(folder)')
    code = os.environ.get('MEGA_CODE')          # a worktree whose build is to be used instead of the live game
    programs = R.binaries(RUNTIME, False)
    if code:
        sys.path.insert(0, str(HERE / 'scenes'))
        import stage
        programs = stage.programs(RUNTIME, Path(code))
    data = R.SANDBOX / f'{m.name}-{box}' / 'rt/data'
    if data.exists() and not R.is_link(data):
        clear(data)
    own = [f / 'HungerRedux' for f in (EXTRA, m.source / 'files') if (f / 'HungerRedux').is_dir()]
    links = [d for d in R.LINKED if not any((f / d).is_dir() for f in own)]       # the others are a mixture, see own_files
    with LINKS:
        before, R.LINKED = R.LINKED, links
        try:
            b = R.sandbox(f'{m.name}-{box}', RUNTIME, programs)
        finally:
            R.LINKED = before
    own_files(m, b, own)
    data_of(m, data)
    trees = b / f'rt/scenes/{m.name}/{m.name}.trees.json'
    if (m.source / trees.name).exists():
        trees.parent.mkdir(exist_ok=True)
        shutil.copy2(m.source / trees.name, trees)
    elif trees.exists():
        trees.unlink()
    if (m.out / 'zones.json').exists():
        trees.parent.mkdir(exist_ok=True)
        shutil.copy2(m.out / 'zones.json', trees.parent / f'{m.name}.zones.json')
    plays = original or m.name
    folder = b / 'HungerRedux/maps' / m.name
    (folder / 'source').mkdir(parents=True, exist_ok=True)
    files_of_map(m, folder)
    vis = m.out / 'baked/world.vis'
    if box != 'bake' and vis.exists() and vis.stat().st_mtime > (m.out / 'world.glb').stat().st_mtime:      # the light is done already
        shutil.copy2(vis, folder / 'world.vis')
        trees.parent.mkdir(exist_ok=True)
        shutil.copy2(m.out / f'baked/{m.name}.lightmap', trees.parent)
    own = os.environ.get('MEGA_VIS')            # a folder with visibility of a newer kind than the one in work/maps
    if own and box != 'bake' and (Path(own) / f'{m.name}.vis').exists():
        shutil.copy2(Path(own) / f'{m.name}.vis', folder / 'world.vis')
    nav = m.out / 'baked/world.nav'
    if box != 'nav' and nav.exists():           # the game itself looks whether it fits
        shutil.copy2(nav, folder / 'world.nav')
    if original:
        f = b / f'HungerRedux/maps/{original}.bsp'
        f.write_bytes((RUNTIME / f'HungerRedux/maps/{original}.bsp').read_bytes().replace(b'trigger_camera', b'info_nothing_x'))
    info = b / 'HungerRedux/gameinfo.txt'
    info.write_text(re.sub(r'max_edicts\s+\d+', 'max_edicts\t8192', info.read_text()))
    settings = [l.strip() for l in (RUNTIME / 'HungerRedux/rt.cfg').read_text(errors='replace').splitlines() if KEYS.match(l) and not l.startswith(('rt_lightmap_bake', 'rt_weather_zone'))]
    return b, [*R.SETUP, *settings, 'rt_lightmap_samples 32', 'hud_draw 0', 'volume 0', 'MP3Volume 0', f'map {plays}', f'@waitmap {plays}', 'con_notifytime 0', *([] if enemies else ['notarget']), '@wait 40']


def run(m, box, lines, size=(960, 540), timeout=110, original=None, enemies=False, until=()):
    """Loads the map and runs console lines, then quits. Returns the console output and how it ended"""
    b, begin = prepare(m, box, original, enemies)
    (b / 'script.txt').write_text('\n'.join([*begin, *lines, '@wait 12', 'quit']) + '\n')
    (b / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(b / "script.txt").as_posix()}"\n')
    text, end = R.launch(b, ['-windowed', '-width', str(size[0]), '-height', str(size[1]), '-dev', '1', '-log', '+exec', 'regress.cfg'], timeout, until=until)
    text = re.sub(r'\^\d', '', text)
    (m.out / f'{box}.log').write_text('\n'.join(l for l in text.splitlines() if not re.match(r'TEST \S+ \S+ count', l)), encoding='utf-8')
    stopped = re.search(r'(Host_Error|Sys_Error|Error: |Vulkan call failed)[^\n]*', text) if end != 'ok' else None
    return text, end + (f', {stopped.group(0)[:200]}' if stopped else '')


def own_files(m, box, own):
    """<source>/files and EXTRA have the layout of a game folder: sounds, models and sprites that are not in the live game"""
    if not own:
        return
    sys.path.insert(0, str(HERE / 'scenes'))
    import stage
    both = box / 'files'
    for f in own:
        for d in f.iterdir():
            if d.is_dir() and d.name not in ('maps', 'scripts'):
                shutil.copytree(d, both / d.name, dirs_exist_ok=True)
            elif d.is_file():
                shutil.copy2(d, box / 'HungerRedux' / d.name)
    for d in both.iterdir():
        stage.overlay(RUNTIME / 'HungerRedux' / d.name, d, box / 'HungerRedux' / d.name)


def sheet(files, titles, target, columns=3, size=(632, 356)):
    from PIL import Image, ImageDraw
    w, h = size
    picture = Image.new('RGB', (columns * w, max(1, (len(files) + columns - 1) // columns) * h))
    draw, bright = ImageDraw.Draw(picture), [min(255, int((v / 255) ** .6 * 255)) for v in range(256)] * 3
    for i, (f, t) in enumerate(zip(files, titles)):
        x, y = i % columns * w, i // columns * h
        if f.exists():
            picture.paste(Image.open(f).convert('RGB').resize(size).point(bright), (x, y))
        draw.text((x + 4, y + 4), t, fill='yellow')
    picture.save(target)
    print(target)


def photos(m, name, places):
    out = m.out / 'shots' / name
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    lines, files = [], []
    for i, p in enumerate(places):
        x, y, z, yaw, pitch = [float(v) for v in p.split(',')]
        files.append(out / f'{i:02}.png')
        lines += [f'test_place {x:g} {y:g} {z:g} {yaw:g}', f'test_look {pitch:g} {yaw:g}', '@wait 30', f'rt_bench_capture "{files[-1].as_posix()}"', '@wait 6']
    return lines, files


def open_window(m, idle=420):
    """A hidden game that stays open and does what `look` writes. Closes when nobody needed it for some minutes"""
    b, begin = prepare(m, 'open')
    ask = b / 'next.txt'
    ask.unlink(missing_ok=True)
    wait = ['fps_max 8', f'echo READY_{time.time():.0f}', f'@next {ask.as_posix()}']
    (b / 'script.txt').write_text('\n'.join([*begin, 'r_drawviewmodel 0', 'god', 'noclip', '@wait 100', *wait]) + '\n')
    (b / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(b / "script.txt").as_posix()}"\n')
    (b / 'used').touch()
    over = threading.Event()
    def close():
        while not over.wait(5):
            if time.time() - (b / 'used').stat().st_mtime > idle:
                ask.write_text('quit\n')
                return
    threading.Thread(target=close, daemon=True).start()
    try:
        text, end = R.launch(b, ['-windowed', '-width', '960', '-height', '540', '-dev', '1', '-log', '+exec', 'regress.cfg'], 7200, until=('nobody ever prints this',))
    finally:
        over.set()
        (b / 'used').unlink(missing_ok=True)
    print(end)


def look(m, name, places):
    """photos from the open window (see open_window), after loading the newest build of the map"""
    more = places[places.index('--') + 1:] if '--' in places else []
    places = places[:places.index('--')] if '--' in places else places
    b = R.SANDBOX / f'{m.name}-open'
    for _ in range(20):         # perhaps it was started a moment ago
        if (b / 'used').exists():
            break
        time.sleep(.5)
    if not (b / 'used').exists():
        print('no open window, this takes longer: python tools/mega.py open', m.name)
        return see(m, name, places, more)
    started, log, folder = time.time(), b / 'output.txt', b / 'HungerRedux/maps' / m.name
    while 'READY' not in log.read_text(encoding='utf-8', errors='replace') and (b / 'used').exists():
        time.sleep(.5)
    (b / 'used').touch()
    before = len(log.read_text(encoding='utf-8', errors='replace'))
    loaded = b / 'loaded.txt'
    stamp = str((m.out / 'world.glb').stat().st_mtime_ns)
    lines, files = photos(m, name, places)
    if not loaded.exists() or loaded.read_text() != stamp:
        files_of_map(m, folder)
        (folder / 'world.vis').unlink(missing_ok=True)
        data_of(m, b / 'rt/data')
        loaded.write_text(stamp)
        lines = [f'map {m.name}', f'@waitmap {m.name}', 'notarget', 'god', 'noclip', '@wait 120', *lines]
    mark = f'READY_{time.time():.2f}'
    ask = b / 'next.txt'
    (b / 'next.tmp').write_text('\n'.join(['fps_max 300', *lines, *more, '@wait 5', 'fps_max 8', f'echo {mark}', f'@next {ask.as_posix()}']) + '\n')
    (b / 'next.tmp').replace(ask)
    while mark not in (text := log.read_text(encoding='utf-8', errors='replace')[before:]) and time.time() - started < 90 and (b / 'used').exists():
        time.sleep(.3)
    (b / 'used').touch() if (b / 'used').exists() else None
    print('\n'.join(l[:200] for l in text.splitlines() if re.search(r'rror|^ object|^Map:|^TEST (?!\S+ \S+ count)|script:', l) and 'Could not load' not in l)[:3000])
    print(f'{time.time() - started:.0f} s')
    sheet(files, [f'{i}: {p}' for i, p in enumerate(places)], m.out / f'{name}.png')


def see(m, name, places, more=()):
    lines, files = photos(m, name, places)
    text, end = run(m, f'see-{name}', ['r_drawviewmodel 0', 'god', 'noclip', '@wait 300', *lines, *more])         # openings fade in
    print(end)
    sheet(files, [f'{i}: {p}' for i, p in enumerate(places)], m.out / f'{name}.png')


def plan(m, area='', part=None):
    """A floor plan from above: floors by height, walls dark, water blue, lamps, monsters and triggers with their names. area: an original
    map, or the beginning of names (a place made with the kit)"""
    from PIL import Image, ImageDraw
    all_ = [e for e in facts(m) if not area or e['root'] == area or e['name'].startswith(area)]
    if not all_:
        raise SystemExit(f'nothing of {area}')
    box = [float(v) for v in part.split(',')] if part else None
    shapes = []
    for e in all_:
        c = e['keys'].get('classname', '')
        if 'v' not in e or e['name'].endswith((' sky', 'invisible walls')) or (c and not c.startswith(('func_wall', 'func_door', 'func_water', 'func_breakable', 'func_ladder', 'func_illus'))):
            continue
        v = np.array(e['v'])
        for f, mat in zip(e['f'], e['m']):
            p = v[f]
            n = np.cross(p, np.roll(p, -1, 0)).sum(0)
            l = np.linalg.norm(n)
            if l > 1 and not mat.startswith(('sky', 'aaatrigger', 'null', 'clip')):
                shapes.append((p, n / l, c))
    P = np.concatenate([p for p, *_ in shapes])
    if box is None:
        box = [*np.percentile(P[:, :2], 1, axis=0), *np.percentile(P[:, :2], 99, axis=0)]
        box = [box[0] - 60, box[1] - 60, box[2] + 60, box[3] + 60]
    k = 1800 / max(box[2] - box[0], box[3] - box[1])
    at = lambda q: (float((q[0] - box[0]) * k), float((box[3] - q[1]) * k))
    picture = Image.new('RGB', (int((box[2] - box[0]) * k), int((box[3] - box[1]) * k) + 40), (24, 26, 30))
    draw = ImageDraw.Draw(picture, 'RGBA')
    floors = sorted((s for s in shapes if s[1][2] > .6), key=lambda s: s[0][:, 2].mean())
    heights = np.array([s[0][:, 2].mean() for s in floors] or [0])
    lo, hi = np.percentile(heights, 3), np.percentile(heights, 97) + 1
    for p, n, c in floors:
        t = float(np.clip((p[:, 2].mean() - lo) / (hi - lo), 0, 1))
        draw.polygon([at(q) for q in p], fill=(40, 90, 170, 110) if c == 'func_water' else (int(70 + 150 * t), int(78 + 130 * t), int(70 + 90 * t), 235))
    for p, n, c in shapes:
        if abs(n[2]) < .3:
            a, b = p[np.argmin(p[:, 0] * n[1] - p[:, 1] * n[0])], p[np.argmax(p[:, 0] * n[1] - p[:, 1] * n[0])]
            draw.line([at(a), at(b)], fill=(230, 150, 60, 255) if c.startswith('func_door') else (12, 12, 14, 230), width=3 if c else 2)
    colors = {'monster': (255, 90, 80), 'item': (120, 255, 120), 'weapon': (120, 255, 120), 'ammo': (120, 255, 120), 'info_player': (90, 200, 255)}
    for e in all_:
        c = e['keys'].get('classname', '')
        light = e.get('type') == 'LIGHT'
        color = (255, 230, 90) if light else next((x for b, x in colors.items() if c.startswith(b)), None)
        if 'at' in e and color:
            x, y = at(e['at'])
            draw.ellipse([x - 4, y - 4, x + 4, y + 4], fill=color)
            if not light:
                draw.text((x + 6, y - 6), c.replace('monster_', ''), fill=color)
        elif c.startswith('trigger_') and 'v' in e:
            v = np.array(e['v'])
            (x0, y0), (x1, y1) = at(v.min(0)), at(v.max(0))
            draw.rectangle([x0, y1, x1, y0], outline=(200, 110, 255, 160))
    y = picture.height - 22
    draw.line([(20, y), (20 + 512 * k, y)], fill='white', width=3)
    draw.text((26 + 512 * k, y - 6), f'512 units = 13 m     floors from {lo:.0f} (dark) to {hi:.0f} (light)     {box[0]:.0f},{box[1]:.0f} to {box[2]:.0f},{box[3]:.0f}', fill='white')
    target = m.out / f'plan{"-" + area.replace(" ", "_") if area else ""}.png'
    picture.save(target)
    print(target)


def pairs(m, area, count=12):
    """Photos of the same places, from where monsters walk and things lie, looking around"""
    from PIL import Image, ImageDraw
    tool, a = BM.converter(), m.layout['areas'][area]
    file, at = a.get('map', area), np.array(a['offset'], float)
    bsp = tool.Bsp(RUNTIME / f'HungerRedux/maps/{file}.bsp')
    spots = [np.array(tool.numbers(e['origin']), float) for e in map(dict, bsp.entities)
             if e.get('classname', '').startswith(('info_node', 'monster_', 'info_player_start', 'item_', 'ammo_', 'weapon_', 'scripted_sequence')) and len(tool.numbers(e.get('origin', ''))) == 3]
    given = [(np.array([-1e6 if v is None else v for v in lo]), np.array([1e6 if v is None else v for v in hi])) for lo, hi, *_ in a.get('gives', ())]
    spots = [p for p in spots if not any((p + at > lo).all() and (p + at < hi).all() for lo, hi in given)] or [np.zeros(3)]
    # far from each other: the next one is always the one that is furthest from all before
    chosen, left = [spots[0]], np.array(spots)
    while len(chosen) < min(count, len(spots)):
        chosen.append(left[np.argmax(np.min([np.linalg.norm(left - c, axis=1) for c in chosen], axis=0))])
    tree = tool.Tree(bsp, 0)
    places = []
    for p in chosen:            # look to where it is open the longest
        far = {}
        for yaw in range(0, 360, 45):
            way = np.array([np.cos(np.radians(yaw)), np.sin(np.radians(yaw)), 0])
            open_ = tree.contents(p + np.array([0, 0, 30]) + way * np.arange(16, 1200, 16)[:, None]) != tool.SOLID
            far[yaw] = int(np.argmin(open_)) if not open_.all() else 999
        up = 40                 # the eyes are 28 above the middle of the player: not into a low ceiling
        while up > -8 and (tree.contents(p + np.array([[0, 0, up + 28.], [0, 0, up + 36.]])) == tool.SOLID).any():
            up -= 8
        places.append((p + np.array([0, 0, up]), max(far, key=far.get)))
    sky = next((dict(e).get('skyname', '') for e in bsp.entities if dict(e).get('classname') == 'worldspawn'), '')
    out = m.out / 'shots' / f'pairs-{area}'
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    def side(which):
        lines = ['r_drawviewmodel 0', 'god', 'noclip', '@wait 400']         # openings fade in
        if which == 'new' and not (m.out / 'zones.json').exists():      # the weather of that area
            lines.insert(0, f'rt_weather_zone "0|{file}|{sky}"')
        for i, (p, yaw) in enumerate(places):
            x, y, z = p + (at if which == 'new' else 0)
            lines += [f'test_place {x:g} {y:g} {z:g} {yaw}', f'test_look 0 {yaw}', '@wait 40', f'rt_bench_capture "{(out / f"{i:02}{which}.png").as_posix()}"', '@wait 6']
        return run(m, f'pairs-{area}-{which}', lines, (800, 450), original=file if which == 'old' else None)[1]
    with ThreadPoolExecutor(2) as pool:
        print(list(pool.map(side, ('old', 'new'))))
    w, h, bright = 400, 225, [min(255, int((v / 255) ** .6 * 255)) for v in range(256)] * 3
    picture = Image.new('RGB', (4 * w, (len(places) + 1) // 2 * h))
    draw = ImageDraw.Draw(picture)
    for i, (p, yaw) in enumerate(places):
        for k, which in enumerate(('old', 'new')):
            f, x, y = out / f'{i:02}{which}.png', (i % 2 * 2 + k) * w, i // 2 * h
            if f.exists():
                picture.paste(Image.open(f).convert('RGB').resize((w - (4 if k else 0), h)).point(bright), (x, y))
            draw.text((x + 4, y + 4), f'{which} {i}: {[round(v) for v in p + (at if k else 0)]}', fill='yellow')
    picture.save(m.out / f'pairs-{area}.png')
    print(m.out / f'pairs-{area}.png')


def walk(m, name, w):
    """One walk: {"from": [x, y, z, yaw, pitch], "do": "+forward|f300|-forward", "reach": [x, y, z], "within": 64}. fN waits N frames (at 60 a second)"""
    out = m.out / 'shots' / f'walk-{name}'
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    x, y, z, yaw, *pitch = w['from']
    pitch = pitch[0] if pitch else 0
    lines, count, files = [f'test_place {x:g} {y:g} {z:g} {yaw:g}', f'test_look {pitch:g} {yaw:g}', 'give item_suit', '@wait 15', 'impulse 100', '@wait 10'], 0, []
    total = sum(int(c[1:]) // 10 for c in w['do'].split('|') if re.fullmatch(r'f\d+', c))
    for c in w['do'].split('|'):
        if re.fullmatch(r'f\d+', c):
            for _ in range(int(c[1:]) // 10):
                lines += [f'test_state s{count}', '@wait 10']
                count += 1
                if count % max(1, total // 11) == 0:
                    files.append(out / f'{count:03}.png')
                    lines.append(f'rt_bench_capture "{files[-1].as_posix()}"')
        else:
            lines.append(c)
    lines.append(f'test_state s{count}')
    text, end = run(m, f'walk-{name}', lines, (800, 450), enemies=w.get('enemies', False))
    way = [[float(v) for v in re.search(r'player at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)', l).groups()] for l in text.splitlines() if re.match(r'TEST s\d+ .*player at', l)]
    if not way:
        return False, f'{name}: {end}, the player was never seen'
    away = np.linalg.norm(np.array(way) - np.array(w['reach'], float), axis=1)
    good = bool(away.min() <= w.get('within', 64))
    step = max(1, len(way) // 12)
    return good, f'{name}: {"ok" if good else "NOT REACHED"}, nearest {away.min():.0f} of {w.get("within", 64)}, {end}' + \
        ('' if good else '\n    ' + ' '.join(str([round(v) for v in p]) for p in [*way[::step], way[-1]]) + f'\n    pictures: {out}')


def walks(m, names=()):
    todo = {n: w for n, w in m.layout.get('walks', {}).items() if not names or n in names}
    with ThreadPoolExecutor(WINDOWS) as pool:
        def one(x):
            good = walk(m, *x)
            print(good[1], flush=True)
            return good
        done = list(pool.map(one, todo.items()))
    if not done:
        print('the layout has no walks yet')
    return all(g for g, _ in done) and bool(done)


# --- checks -------------------------------------------------------------------------------------------------------------

def ladders(m):
    """climbs every ladder from both sides; a ladder nobody gets up is reported"""
    places, steps = [], ['god', 'notarget']
    fine = [np.array(b[:2], float) for b in m.layout.get('fine', ())]        # tried by hand
    for e in json.loads((m.out / 'facts.json').read_text(encoding='utf-8')):
        if e['keys'].get('classname') != 'func_ladder' or 'v' not in e:
            continue
        v = np.array(e['v'])
        lo, hi = v.min(0), v.max(0)
        if any(((lo + hi) / 2 >= a).all() and ((lo + hi) / 2 <= b).all() for a, b in fine):
            continue
        thin = int(np.argmin((hi - lo)[:2]))
        for side in (-1, 1):
            p = (lo + hi) / 2
            p[thin] += side * ((hi - lo)[thin] / 2 + 15)
            p[2] = lo[2] + 40
            yaw = {(0, -1): 0, (0, 1): 180, (1, -1): 90, (1, 1): 270}[thin, side]
            n = f'L{len(places)}'
            places.append((n, e, lo, hi))
            steps += [f'test_place {p[0]:g} {p[1]:g} {p[2]:g} {yaw}', f'test_look -60 {yaw}', '@wait 3', f'test_state {n}a',
                      '+forward', '@wait 30', f'test_state {n}b', '-forward']
    if not places:
        return []
    text, _ = run(m, 'ladders', steps, (640, 360), 60 + len(places))
    z = {a: float(b) for a, b in re.findall(r'TEST (L\d+[ab]) .*?player at \S+ \S+ (\S+)', text)}
    best = {}
    for n, e, lo, hi in places:
        k = (e['root'], e['name'], tuple(lo.round().tolist()), round(float(hi[2] - lo[2])))
        best[k] = max(best.get(k, -999), z.get(n + 'b', 0) - z.get(n + 'a', 0))
    bad = [k for k, up in best.items() if up < min(24, k[3] / 4)]
    print(f'ladders: {len(best) - len(bad)} of {len(best)} climbed' + ''.join(f'\n  not climbed: {k[0]} {k[1]} at {k[2]}, {k[3]} high' for k in bad))
    return bad


def facts(m):
    return json.loads((m.out / 'facts.json').read_text())


def originals(m):
    tool = BM.converter()
    return {n: [dict(e) for e in tool.Bsp(RUNTIME / f'HungerRedux/maps/{a.get("map", n)}.bsp').entities] for n, a in m.layout['areas'].items()}


def removed(name):
    """Names of things that a map fix removes on purpose"""
    f = RUNTIME / f'HungerRedux/mapfixes/{name}.txt'
    return set(re.findall(r'^\s*remove\s+targetname\s+(\S+)', f.read_text(errors='replace'), re.M)) if f.exists() else set()


def compare(m):
    """What the original maps had and the joined one has not, by area and class"""
    lost = 0
    all_ = facts(m)
    there = Counter((e['root'], e['keys'].get('classname', '').lower()) for e in all_)
    skip = re.compile(r'^(worldspawn|light.*|info_landmark|trigger_changelevel|info_player.*|infodecal|trigger_transition|item_.*|weapon_.*|ammo_.*|)$')
    for n, entities in originals(m).items():
        file = m.layout['areas'][n].get('map', n)
        gone = removed(file)
        for c, k in sorted(Counter(e.get('classname', '').lower() for e in entities if e.get('targetname') not in gone).items()):
            if not skip.match(c) and there[n, c] < k:
                print(f'  {n}: {c} {k} -> {there[n, c]}')
                lost += k - there[n, c]
        # weapons and items come from the list of the balance, not from the original map
        f = RUNTIME / f'HungerRedux/pickups/{file}.txt'
        if f.exists():
            want = Counter(l.split()[1] for l in f.read_text(errors='replace').splitlines() if re.match(r'\w+\s+(item|weapon|ammo)_', l))
            for c, k in want.items():
                if there[n, c] < k:
                    print(f'  {n}: {c} {k} -> {there[n, c]} (list of pickups)')
                    lost += k - there[n, c]
    print(f'{lost} objects of the originals are not there: each has to be a double, or part of the walls')


def names(m):
    """Who asks for a name that nobody has, though the original had it"""
    all_ = facts(m)
    have = {e['keys'].get(k, '') for e in all_ for k in ('targetname', 'netname')}
    had = {e.get('targetname') for es in originals(m).values() for e in es} - {None}
    for n, a in m.layout['areas'].items():
        had -= removed(a.get('map', n))
    bad = 0
    for e in all_:
        k = e['keys']
        for key in ('target', 'killtarget', 'master', 'message', 'm_iszEntity', 'TriggerTarget', 'landmark'):
            if k.get(key) in had and k[key] not in have:
                print(f'  {e["root"]} {e["name"]}: {key} {k[key]} is gone')
                bad += 1
        if k.get('classname') == 'multi_manager':
            for key in k:
                if key.split('#')[0] in had and key.split('#')[0] not in have:
                    print(f'  {e["root"]} {e["name"]}: fires {key}, which is gone')
                    bad += 1
    print(f'{bad} names are missing')
    return not bad


def check(m):
    import map_overlap
    print('--- entities')
    compare(m)
    good = names(m)
    all_ = facts(m)
    count = sum(e['keys'].get('classname', '') != '' for e in all_)
    print(f'{count} objects with a class (the game has room for about 7,500), {sum("v" in e and e["keys"].get("classname", "") != "" for e in all_)} parts with a shape (3,300)')
    outside = [e['name'] for e in all_ if 'at' in e and np.abs(e['at']).max() > 65000]
    if outside:
        print('  outside of the world:', outside[:9])
        good = False
    print('--- walls')
    good &= not map_overlap.main(m.file, m.out / 'facts.json', RUNTIME / 'HungerRedux/maps')
    print('--- the game')
    text, end = run(m, 'holes', ['noclip', 'map_edit holes', '@wait 5', 'test_state end'])
    print(end)
    found = [l for l in dict.fromkeys(text.splitlines()) if re.search(r'^Map:|hole|script error|no free edicts|overflow|too many|can.t find|bad ', l, re.I)]
    print('\n'.join('  ' + l[:160] for l in found[:40]))
    good &= end == 'ok' and 'no holes' in text
    print('--- ladders')
    good &= not ladders(m)
    print('--- walks')
    good &= walks(m)
    print('ALL GOOD' if good else 'NOT FINISHED')
    return good


def gates(m):
    """The level changes between the maps, from the original files: here and there, and how far they are off in the layout"""
    es, tool = originals(m), BM.converter()
    at = {n: np.array(a['offset'], float) for n, a in m.layout['areas'].items()}
    of = {a.get('map', n): n for n, a in m.layout['areas'].items()}
    mark = lambda n, name: next((np.array(tool.numbers(e['origin'])) for e in es[n] if e.get('classname') == 'info_landmark' and e.get('targetname', '').lower() == name.lower()), None)
    for n, entities in es.items():
        bsp = tool.Bsp(RUNTIME / f'HungerRedux/maps/{m.layout["areas"][n].get("map", n)}.bsp')
        for e in entities:
            if e.get('classname') != 'trigger_changelevel':
                continue
            box = ''
            if e.get('model', '').startswith('*'):
                b = bsp.models[int(e['model'][1:])]
                box = f'{(np.array(b["mins"]) + at[n]).round().astype(int).tolist()} to {(np.array(b["maxs"]) + at[n]).round().astype(int).tolist()}'
            to, off = of.get(e.get('map', '').lower()), 'leads out of the mega map'
            if to:
                p, q = mark(n, e.get('landmark', '')), mark(to, e.get('landmark', ''))
                off = 'no landmark' if p is None or q is None else f'off by {(p + at[n] - q - at[to]).round().astype(int).tolist()}'
            print(f'{n} -> {e.get("map")} {e.get("landmark", "")} {box} {e.get("targetname", "")} {"only by trigger" if int(float(e.get("spawnflags", 0))) & 2 else ""} | {off}')


def bake(m):
    """Works out the baked light and what can be seen from where, as the game does at the first start. `play` takes them along"""
    out = m.out / 'baked'
    out.mkdir(parents=True, exist_ok=True)
    light = R.SANDBOX / f'{m.name}-bake/rt/scenes/{m.name}/{m.name}.lightmap'
    for f in (light, R.SANDBOX / f'{m.name}-bake/HungerRedux/maps/{m.name}/world.vis'):
        f.unlink(missing_ok=True)
    # it needs the memory of two windows: one at a time, and only one other window next to it
    # 'measure': a measurement of the speed takes all windows, and each of the two would hold some and wait for the other forever
    with R.window(1, 'bake'), R.window(1, 'measure'), R.window():
        text, end = run(m, 'bake', ['rt_lightmap_samples 512', 'god', '@wait 9999999'], (320, 180), 1800, until=('Lightmap bake finished', 'places of'))
    print(end, *[l for l in text.splitlines() if 'Lightmap bake' in l or 'places of' in l], sep='\n  ')
    if end != 'ok':
        return False
    shutil.copy2(light, out)
    shutil.copy2(R.SANDBOX / f'{m.name}-bake/HungerRedux/maps/{m.name}/world.vis', out)
    return nav(m)


def nav(m):
    """Finds out where monsters can walk (world.nav), without a window, in about half a minute. The first start would do it too, in the background"""
    import nav_check
    return nav_check.make(m)


def game_folder(maps, name, start, worlds=None):
    """work/<name>: a game folder of its own with these big maps, with the player's settings. `start`: a map, or None for the menu"""
    sys.path.insert(0, str(HERE / 'scenes'))
    import stage
    program = R.ROOT / f'work/{name}/rt_bin/xash3d.exe'
    try:
        if program.exists():
            open(program, 'r+b').close()
    except OSError:
        sys.exit(f'work/{name}: somebody plays there right now. Nothing changed')
    # what was changed there and in the live game with F10 goes into the new one
    for folder in (RUNTIME, program.parents[1]):
        map_edits.keep_library(folder)
        for m in maps:
            map_edits.keep(folder, m)
    scene = R.ROOT / f'work/maps/scenes/{name}'
    shutil.rmtree(scene, ignore_errors=True)
    if EXTRA.exists():
        shutil.copytree(EXTRA, scene)
    for m in maps:
        folder, looks = scene / 'HungerRedux/maps' / m.name, scene / f'rt/scenes/{m.name}'
        (folder / 'source').mkdir(parents=True)
        looks.mkdir(parents=True, exist_ok=True)
        for f in ('world.glb', 'source/base.glb'):
            shutil.copy2(m.out / 'world.glb', folder / f)
        map_edits.install(folder, m)
        if (m.source / 'script.lua').exists():
            shutil.copy2(m.source / 'script.lua', folder / 'script.lua')
        vis, light = m.out / 'baked/world.vis', m.out / f'baked/{m.name}.lightmap'
        if vis.exists() and vis.stat().st_mtime > (m.out / 'world.glb').stat().st_mtime:
            shutil.copy2(vis, folder / 'world.vis')
            shutil.copy2(light, looks)
            other = Path(os.environ.get('MEGA_VIS') or '-') / f'{m.name}.vis'
            if other.exists():
                shutil.copy2(other, folder / 'world.vis')
        else:
            print(f'{m.name}: no baked light for this version. Run bake first, or the first start does it in the background')
        if (m.out / 'baked/world.nav').exists():
            shutil.copy2(m.out / 'baked/world.nav', folder / 'world.nav')
        if (m.out / 'zones.json').exists():
            shutil.copy2(m.out / 'zones.json', looks / f'{m.name}.zones.json')
        if (m.source / f'{m.name}.trees.json').exists():
            shutil.copy2(m.source / f'{m.name}.trees.json', looks)
        if (m.source / 'files').exists():
            shutil.copytree(m.source / 'files', scene, dirs_exist_ok=True)
        if (m.out / 'data').exists():
            shutil.copytree(m.out / 'data', scene / 'rt/nothing', dirs_exist_ok=True)       # goes over the links to rt/data
    if worlds:
        (scene / 'HungerRedux/maps/worlds.txt').write_text(''.join(f'{k} {v}\n' for k, v in worlds.items()))
    code = Path(os.environ.get('MEGA_CODE') or R.ROOT / R.STATE['source'])
    data = R.ROOT / f'work/{name}/rt/data'
    if data.exists() and not R.is_link(data):
        clear(data)
    box = stage.stage(RUNTIME, R.ROOT / f'work/{name}', scene, code, True)
    info = box / 'HungerRedux/gameinfo.txt'
    text = re.sub(r'max_edicts\s+\d+', 'max_edicts\t8192', info.read_text())
    if (EXTRA / 'HungerRedux/maps/ride').exists():          # a new game begins with the ride
        text = re.sub(r'startmap\s+"\w+"', 'startmap\t\t"ride"', text)
    info.write_text(text)
    (box / 'StartGame.cmd').write_text(f'@echo off\nrem {", ".join(m.name for m in maps)} in a game folder of its own.\ncd /d "%~dp0"\n"rt_bin\\xash3d.exe" -game HungerRedux -console -developer 1{f" +map {start}" if start else ""} %*\n')
    shutil.rmtree(scene)
    print(box / 'StartGame.cmd')
    return box


def play(m):
    game_folder([m], f'{m.name}-try', m.name)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('new', 'build', 'check', 'walks', 'see', 'pairs', 'gates', 'bake', 'nav', 'play', 'ladders', 'quick', 'open', 'look', 'plan'))
    ap.add_argument('name')
    ap.add_argument('more', nargs='*')
    a = ap.parse_args([x if not re.match(r'--?\d|--$', x) else ' ' + x for x in sys.argv[1:]])
    m = Map(a.name)
    more = [x.strip() for x in a.more]
    if a.what == 'new':
        return new(m, more)
    if not m.layout:
        ap.error(f'there is no {m.file}')
    if a.what == 'plan':
        part = next((x for x in more if x.count(',') == 3), None)
        return plan(m, ' '.join(x for x in more if x != part), part)
    if a.what == 'quick':
        return quick(m, more)
    if a.what == 'open':
        return open_window(m)
    if a.what == 'look':
        return look(m, more[0], more[1:])
    if a.what == 'see':
        return see(m, more[0], more[1:])
    if a.what == 'pairs':
        return pairs(m, more[0], int(more[1]) if len(more) > 1 else 12)
    if a.what == 'walks':
        return 0 if walks(m, more) else 1
    result = {'build': build, 'check': check, 'gates': gates, 'bake': bake, 'nav': nav, 'play': play, 'ladders': lambda m: not ladders(m)}[a.what](m)
    return 1 if result is False else 0


if __name__ == '__main__':
    sys.exit(main())
