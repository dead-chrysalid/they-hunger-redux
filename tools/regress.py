"""Regression checks: run the game by itself and compare what happens with a saved baseline.

    python tools/regress.py                 # every check, about two and a half minutes
    python tools/regress.py room            # a map made in Blender
    python tools/regress.py edit            # changing a map while it runs
    python tools/regress.py world           # maps, entities and collision, without graphics
    python tools/regress.py play            # movement, save and load, level changes, rendering
    python tools/regress.py --built         # test the last build before it is deployed
    python tools/regress.py --accept        # the differences are intended: make them the new baseline

See docs/regression-tests.md. The game runs in its own folders under
work/regress, so settings and saves of the playtest runtime are never touched.
"""
import argparse
import concurrent.futures as cf
import contextlib
import importlib.util
import json
import msvcrt
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

# the main checkout, also when this runs from a worktree
ROOT = Path(subprocess.run(['git', '-C', str(Path(__file__).resolve().parent), 'rev-parse', '--path-format=absolute',
                            '--git-common-dir'], capture_output=True, text=True, check=True).stdout.strip()).parent
BASELINE = ROOT / 'repos/content/.workspace/regress'
SANDBOX = ROOT / 'work/regress'
STATE = json.loads((ROOT / 'work/active-feature.json').read_text(encoding='utf-8-sig'))

# What the new programs need and the live game does not have yet, in the layout of a game folder. Only with --built
EXTRA = ROOT / 'work/maps/extra'
with_extra = False

# Data folders the game only reads
LINKED = ['events', 'gfx', 'looks', 'mapfixes', 'media', 'models', 'pickups', 'resource', 'sound', 'sprites']
FILES = ['*.wad', 'delta.lst', 'gameinfo.txt', 'skill.cfg', 'titles.txt', 'weapon_guide_framing.txt']

# Console lines that mean something is wrong. Known ones are part of the baseline.
TROUBLE = re.compile(r"error|can't|cannot|couldn't|could not|missing|invalid|failed|unknown|not found|no such|overflow|"
                     r'bad |stuck|warning|unable|out of', re.I)
# ... except these, which depend on the moment or the computer
NOISE = re.compile(r'Schedule Failed|Failed to move|xashcomm|TEST |rt_bench|Benchmark|networking|network|Server IP|'
                   r'Hot-reloaded|config\.cfg|rt\.cfg|video\.cfg|game\.cfg|userconfig|room_type|autoexec|joystick|vgui|gamepad', re.I)

WORLD_WORKERS = 6
WORLD_SECONDS = 3.0
PLAY_WORKERS = 2        # three and a bake kept the graphics card busy for so long that Neon's screens suffered
SILENCE = 60    # seconds without console output that mean the game is stuck


# --- folders to run in ---------------------------------------------------------------------------

def is_link(path):
    try:
        os.readlink(path)
        return True
    except OSError:
        return False


def unmix(folder):
    """Removes a folder of links and copies that stage.overlay made. Links go first, never what they point to"""
    for f in list(folder.iterdir()):
        if is_link(f):
            os.rmdir(f)
        elif f.is_dir():
            unmix(f)
        else:
            f.unlink()
    os.rmdir(folder)


def link(target, path):
    target = Path(os.path.realpath(target))
    if is_link(path):
        if Path(os.path.realpath(path)) == target:
            return
        os.rmdir(path)      # removes the link, not what it points to
    subprocess.run(['cmd', '/c', 'mklink', '/J', str(path), str(target)], check=True, capture_output=True)


def refresh(src, dst):
    s = src.stat()
    if dst.exists() and dst.stat().st_size == s.st_size and abs(dst.stat().st_mtime - s.st_mtime) < 0.01:
        return
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def binaries(runtime, built):
    """Where each program file comes from: the runtime, or the build folders of the active feature."""
    found = {f'rt_bin/{f.name}': f for f in (runtime / 'rt_bin').iterdir() if f.is_file()}
    for side in ('dlls/einar_amd64.dll', 'cl_dlls/client_amd64.dll'):
        found[f'HungerRedux/{side}'] = runtime / 'HungerRedux' / side
    found['rt/shaders'] = runtime / 'rt/shaders'
    if built:
        # the worktree this file is in, or the active feature when it is started from the main folder
        here = Path(__file__).resolve().parents[1]
        code = here if here.parent == ROOT / 'work' else ROOT / STATE['source']
        for name, path in {
            'rt_bin/RayTracedGL1.dll': code / 'rtgl1/Build/x64-Release/Release/RayTracedGL1.dll',
            'rt_bin/ref_gl.dll': code / 'engine/ref/gl/x64/Release/ref_gl.dll',
            'rt_bin/menu.dll': code / 'mainui/x64/Release/menu.dll',
            'rt_bin/xash.dll': code / 'engine/engine/x64/Release/xash.dll',
            'HungerRedux/dlls/einar_amd64.dll': code / 'sdk/build/dlls/Release/einar_amd64.dll',
            'HungerRedux/cl_dlls/client_amd64.dll': code / 'sdk/build/cl_dll/Release/client_amd64.dll',
            # shaders have to match the renderer
            'rt/shaders': code / 'rtgl1/Build/x64-Release/shaders',
        }.items():
            if path.exists():
                found[name] = path
    return found


def sandbox(name, runtime, programs):
    box = SANDBOX / name
    game, live = box / 'HungerRedux', runtime / 'HungerRedux'
    (game / 'maps/graphs').mkdir(parents=True, exist_ok=True)
    (box / 'rt').mkdir(exist_ok=True)
    for rel, src in programs.items():
        (link if src.is_dir() else refresh)(src, box / rel)
    link(runtime / 'valve', box / 'valve')
    extra = {d.name: d for d in (EXTRA / 'HungerRedux').iterdir()} if with_extra and EXTRA.exists() else {}
    for d in LINKED:
        if d in extra:
            sys.path.insert(0, str(Path(__file__).resolve().parent / 'scenes'))
            import stage
            stage.overlay(live / d, extra[d], game / d)
        elif (live / d).exists():
            if (game / d).is_dir() and not is_link(game / d):
                unmix(game / d)
            link(live / d, game / d)
    for f in extra.values():
        if f.is_file():
            refresh(f, game / f.name)
    for d in ('data', 'mat', 'textures'):
        if (runtime / 'rt' / d).exists():
            link(runtime / 'rt' / d, box / 'rt' / d)
    # a map from Blender saves its baked light, F10 its lights: not into the real scenes
    scenes = box / 'rt/scenes'
    if is_link(scenes):
        os.rmdir(scenes)
    scenes.mkdir(exist_ok=True)
    for d in (runtime / 'rt/scenes').iterdir():
        if d.is_dir() and not (live / 'maps' / d.name / 'world.glb').exists():
            link(d, scenes / d.name)
    for f in (runtime / 'rt').glob('*.ktx2'):
        refresh(f, box / 'rt' / f.name)
    for pattern in FILES:
        for f in live.glob(pattern):
            refresh(f, game / f.name)
    # the game may rewrite node graphs, so it gets copies
    # no worlds.txt: level changes of the originals are to lead to the originals
    for f in [*(live / 'maps').glob('*.bsp'), *(f for f in (live / 'maps').glob('*.txt') if f.name != 'worlds.txt'), *(live / 'maps/graphs').glob('*.n*')]:
        refresh(f, game / f.relative_to(live))
    # map scripts, and none that a check has left here
    for f in [*(game / 'maps').glob('*/script.lua'), *(game / 'scripts').glob('**/*.lua')]:
        f.unlink()
    for f in [*(live / 'maps').glob('*/script.lua'), *(live / 'scripts').glob('**/*.lua')]:
        refresh(f, game / f.relative_to(live))
    for f in ('config.cfg', 'rt.cfg', 'video.cfg', 'config.cfg.bak', 'rt.cfg.bak', 'video.cfg.bak'):
        (game / f).unlink(missing_ok=True)
    if (runtime / 'RayTracedGL1.json').exists():
        refresh(runtime / 'RayTracedGL1.json', box / 'RayTracedGL1.json')
    return box


def somebody_plays():
    """a game runs from one of the folders to play in: Windows does not let anybody write into a program that runs"""
    for exe in (ROOT / 'work').glob('*/rt_bin/xash3d.exe'):
        try:
            open(exe, 'r+b').close()
        except PermissionError:
            return True
        except OSError:
            pass
    return False


@contextlib.contextmanager
def window(places=PLAY_WORKERS, kind=''):
    """Waits for one of the places for windows with graphics. All tests of all sessions share them: more fill up the memory of the graphics card.
    While somebody plays there is only one: two tests that started next to a game have closed it (out of memory, no report)"""
    folder = SANDBOX / 'places'
    folder.mkdir(parents=True, exist_ok=True)
    files, mine = [open(folder / f'{kind}{i}', 'a+b') for i in range(places)], None
    try:
        while mine is None:
            if kind and somebody_plays():           # baking takes the whole graphics card
                time.sleep(5)
                continue
            for f in files[:1] if not kind and somebody_plays() else files:
                f.seek(0)
                try:
                    msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
                    mine = f
                    break
                except OSError:
                    pass
            else:
                time.sleep(0.5)
        yield
    finally:
        if mine:
            mine.seek(0)
            msvcrt.locking(mine.fileno(), msvcrt.LK_UNLCK, 1)
        for f in files:
            f.close()


def launch(box, args, timeout, graphics=True, until=()):
    """Run the game and return its console output and how it ended. Closes it when it falls silent, or when all of `until` was printed."""
    with window() if graphics else contextlib.nullcontext():
        return started_in(box, args, timeout, until)


def started_in(box, args, timeout, until=()):
    log = box / 'output.txt'
    with open(log, 'wb') as out:
        p = subprocess.Popen([str(box / 'rt_bin/xash3d.exe'), '-game', 'HungerRedux', '-noip', *args],
                             cwd=box, stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                             env={**os.environ, 'RTGL1_PRESENT_EVERY': '64',       # else 7 frames a second when the screen is off
                                  'XASH_QUIET': '1'},       # beside the screens, without keyboard and mouse: somebody works here
                             creationflags=getattr(subprocess, 'BELOW_NORMAL_PRIORITY_CLASS', 0))
        started = heard = time.time()
        size, end = 0, None
        while end is None:
            try:
                code = p.wait(1)
                end = 'ok' if code == 0 else f'exit code {code & 0xffffffff:#x}'
            except subprocess.TimeoutExpired:
                now, grown = time.time(), log.stat().st_size
                if grown != size:
                    size, heard = grown, now
                if until and all(u in log.read_text(encoding='utf-8', errors='replace') for u in until):
                    p.kill()
                    p.wait()
                    end = 'ok'
                elif not until and now - heard > SILENCE or now - started > timeout:
                    p.kill()
                    p.wait()
                    end = f'stuck, closed after {now - started:.0f} s'
    return log.read_text(encoding='utf-8', errors='replace'), end


def split(items, sizes, n):
    """Share the maps out so that every process has about the same work."""
    parts = [[0, []] for _ in range(n)]
    for item in sorted(items, key=lambda i: -sizes[i]):
        part = min(parts, key=lambda p: p[0])
        part[0] += sizes[item]
        part[1].append(item)
    return [p[1] for p in parts if p[1]]


def trouble(text):
    """Distinct console complaints, per map."""
    found, current = {}, None
    for line in text.splitlines():
        line = re.sub(r'^\[[^\]]*\] ?', '', re.sub(r'\^\d', '', line)).strip()
        if line.startswith('Spawn Server: '):
            current = line[14:].strip()
        elif current and TROUBLE.search(line) and not NOISE.search(line):
            found.setdefault(current, set()).add(re.sub(r'-?\d+\.\d+|\b\d{2,}\b', '#', line)[:200])
    return found


# --- maps without graphics ------------------------------------------------------------------------

def finished(report):
    return report.exists() and report.read_text(encoding='utf-8', errors='replace').rstrip().endswith('done')


def world(runtime, programs, maps, ask=None, name='world', converted=None):
    """ask: recorded collision queries to answer instead of choosing new ones, {map: lines}
    converted: {map: its world.glb}, played under the name of the original"""
    out = SANDBOX / f'{name}-out'
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    for m, lines in (ask or {}).items():
        (out / f'{m}.ask').write_text('\n'.join(lines) + '\n')
    sizes = {m: 2_000_000 + (runtime / f'HungerRedux/maps/{m}.bsp').stat().st_size for m in maps}

    def work(i, part):
        box = sandbox(f'{name}{i}', runtime, programs)
        for m, glb in (converted or {}).items():
            (box / 'HungerRedux/maps' / m).mkdir(exist_ok=True)
            shutil.copy(glb, box / 'HungerRedux/maps' / m / 'world.glb')
        (box / 'HungerRedux/regress.cfg').write_text(
            'sv_cheats 1\nskill 1\nsys_ticrate 100\n'
            f'test_run "{(box / "maps.lst").as_posix()}" "{out.as_posix()}" {WORLD_SECONDS}\n')
        text, ends, left = '', {}, part
        while left:
            (box / 'maps.lst').write_text('\n'.join(left))
            more, end = launch(box, ['-dedicated', '-dev', '2', '+map', left[0], '+exec', 'regress.cfg'], 30 + 12 * len(left))
            text += more
            left = [m for m in left if not finished(out / f'{m}.txt')]
            if left:
                ends[left[0]] = end     # this one broke the run, go on with the others
                left = left[1:]
        return part, text, ends

    results, problems = {}, []
    with cf.ThreadPoolExecutor(WORLD_WORKERS) as pool:
        for part, text, ends in pool.map(lambda a: work(*a), enumerate(split(maps, sizes, WORLD_WORKERS))):
            complaints = trouble(text)
            for m in part:
                if m in ends:
                    problems.append(f'{m}: did not finish ({ends[m]})')
                    continue
                lines = (out / f'{m}.txt').read_text(encoding='utf-8', errors='replace').splitlines()
                results[m] = {
                    # what has no class name is left over from the map before
                    'ent': sorted(l for l in lines if l.startswith('ent ') and not l.startswith('ent  ')),
                    'collision': [l for l in lines if l.startswith(('point ', 'trace ', 'brush '))],
                    'after': {l.split()[1]: int(l.split()[2]) for l in lines if l.startswith('after ') and '(unnamed)' not in l},
                    'console': sorted(complaints.get(m, ())),
                }
    return results, problems


def numbers_differ(a, b, tolerance):
    a, b = a.split(), b.split()
    if len(a) != len(b):
        return True
    for x, y in zip(a, b):
        if x != y:
            try:
                if abs(float(x) - float(y)) > tolerance:
                    return True
            except ValueError:
                return True
    return False


def compare_world(old, new):
    found = []
    for m in sorted(old.keys() | new.keys()):
        if m not in new:
            continue    # reported as unfinished
        if m not in old:
            found.append(f'{m}: not in the baseline')
            continue
        a, b = old[m], new[m]
        gone, extra = Counter(a['ent']) - Counter(b['ent']), Counter(b['ent']) - Counter(a['ent'])
        if gone or extra:
            found.append(f'{m}: spawned entities differ, {sum(gone.values())} gone, {sum(extra.values())} new')
            found += [f'    - {l[4:]}' for l in list(gone)[:3]] + [f'    + {l[4:]}' for l in list(extra)[:3]]
        if len(a['collision']) != len(b['collision']):
            found.append(f'{m}: {len(a["collision"])} collision checks became {len(b["collision"])}')
        else:
            bad = [(x, y) for x, y in zip(a['collision'], b['collision']) if x != y and numbers_differ(x, y, 0.001)]
            if bad:
                found.append(f'{m}: {len(bad)} of {len(a["collision"])} collision checks differ')
                found += [f'    - {bad[0][0]}', f'    + {bad[0][1]}']
        for c in sorted(a['after'].keys() | b['after'].keys()):
            x, y = a['after'].get(c, 0), b['after'].get(c, 0)
            if abs(x - y) > max(2, 0.1 * max(x, y)):
                found.append(f'{m}: after {WORLD_SECONDS:.0f} s there are {y} {c}, there were {x}')
        for line in sorted(set(b['console']) - set(a['console'])):
            found.append(f'{m}: new console message: {line}')
    return found


# --- playing the maps -----------------------------------------------------------------------------

# Buttons and how long they are held, in frames of 1/50 s. The same walk on every map.
WALK = [
    ('forward', ['+forward'], 60),
    ('jump', ['+jump'], 5),
    ('land', ['-jump'], 45),
    ('strafe', ['-forward', '+moveright'], 50),
    ('back', ['-moveright', '+back'], 50),
    ('duck', ['+duck'], 40),
    ('stand', ['-duck', '-back'], 40),
]
PICTURE = (64, 36)


def bsp_entities(path):
    data = path.read_bytes()
    offset, length = (int.from_bytes(data[p:p + 4], 'little') for p in (4, 8))
    for block in re.findall(r'\{(.*?)\}', data[offset:offset + length].decode('latin1'), re.S):
        yield dict(re.findall(r'"([^"]*)"\s+"([^"]*)"', block))


def level_change(runtime, name, maps):
    for e in bsp_entities(runtime / f'HungerRedux/maps/{name}.bsp'):
        if e.get('classname') == 'trigger_changelevel' and e.get('map', '').lower() in maps and e.get('landmark'):
            return e['map'].lower(), e['landmark']
    return None


def play_script(runtime, name, maps, out):
    lines = [f'map {name}', f'@waitmap {name}', '@wait 5', 'god', 'notarget', '@wait 95', 'test_state start']
    for label, buttons, frames in WALK:
        lines += [*buttons, f'@wait {frames}', f'test_state {label}']
    lines += [f'rt_bench_capture "{(out / (name + ".png")).as_posix()}"', '@wait 5',
              'test_state saved', 'save regress', '@wait 10', 'load regress', f'@waitmap {name}', '@wait 10', 'test_state loaded']
    change = level_change(runtime, name, maps)
    if change:
        # Do not wait for a map by name: the player can arrive inside the next level change and travel on.
        lines += [f'changelevel2 {change[0]} {change[1]}', '@wait 40', f'test_state from_{name}']
    return lines


def picture(path):
    from PIL import Image
    with Image.open(path) as image:
        return list(image.convert('L').resize(PICTURE, Image.BOX).tobytes())


def play(runtime, programs, maps):
    out = SANDBOX / 'play'
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    sizes = {m: 1 for m in maps}

    def work(i, part):
        box = sandbox(f'play{i}', runtime, programs)
        lines = ['sv_cheats 1', 'skill 1', 'rt_vsync 0', 'fps_max 1000', 'host_framerate 0.02', 'cl_inv_showcase 0',
                 'volume 0', 'MP3Volume 0']
        for m in part:
            lines += play_script(runtime, m, maps, out)
        (box / 'script.txt').write_text('\n'.join([*lines, '@wait 5', 'quit']) + '\n')
        (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
        return part, *launch(box, ['-windowed', '-width', '640', '-height', '360', '-dev', '1', '-log', '+exec', 'regress.cfg'],
                             60 + 15 * len(part))

    results, problems = {}, []
    with cf.ThreadPoolExecutor(PLAY_WORKERS) as pool:
        for part, text, end in pool.map(lambda a: work(*a), enumerate(split(maps, sizes, 1 + len(maps) // 15))):
            complaints, states, visited = trouble(text), {}, []
            for line in text.splitlines():
                w = line.split()
                if line.startswith('Spawn Server: '):
                    visited.append(w[2].lower())
                if len(w) > 4 and w[0] == 'TEST':
                    state = states.setdefault((w[1][5:], w[1]) if w[1].startswith('from_') else (w[2], w[1]), {'player': '', 'count': {}, 'visited': []})
                    if w[3] == 'player':
                        state['player'] = ' '.join(w[4:])
                        state['visited'], visited = visited, []
                    elif w[3] == 'count':
                        state['count'][' '.join(w[4:-1])] = int(w[-1])
            for m in part:
                mine = {label: s for (where, label), s in states.items() if where == m}
                wanted = ['start', *[w[0] for w in WALK], 'saved', 'loaded', *([f'from_{m}'] if level_change(runtime, m, maps) else [])]
                absent = [w for w in wanted if w not in mine]
                if absent:
                    problems.append(f'{m}: stopped before "{absent[0]}" ({end})')
                    continue
                change = level_change(runtime, m, maps)
                if change and change[0] not in mine[f'from_{m}']['visited']:
                    problems.append(f'{m}: the level change to {change[0]} did not happen')
                png = out / f'{m}.png'
                if not png.exists():
                    problems.append(f'{m}: no screenshot')
                    continue
                results[m] = {'states': mine, 'picture': picture(png), 'console': sorted(complaints.get(m, ()))}
            if end != 'ok':
                problems.append(f'the game closed badly after {part[-1]}: {end}')
    return results, problems


def compare_play(old, new):
    found = []
    for m, b in sorted(new.items()):
        saved, loaded = b['states']['saved'], b['states']['loaded']
        for c in sorted(saved['count'].keys() | loaded['count'].keys()):
            x, y = saved['count'].get(c, 0), loaded['count'].get(c, 0)
            # some things are never saved, gibs for example: the baseline shows the same then
            known = m in old and [old[m]['states'][w]['count'].get(c, 0) for w in ('saved', 'loaded')] == [x, y]
            if abs(x - y) > max(2, 0.1 * max(x, y)) and not known:
                found.append(f'{m}: {x} {c} saved, {y} loaded')
        if max(b['picture']) < 8:
            found.append(f'{m}: the picture is black')
        if m not in old:
            found.append(f'{m}: not in the baseline')
            continue
        a = old[m]
        for label, s in b['states'].items():
            if label not in a['states'] or label.startswith('from_'):
                continue
            if numbers_differ(a['states'][label]['player'], s['player'], 1.0):
                found += [f'{m}: the walk differs at "{label}"', f'    - {a["states"][label]["player"]}', f'    + {s["player"]}']
                break
        off = sum(abs(x - y) for x, y in zip(a['picture'], b['picture'])) / len(b['picture'])
        if off > 12:
            found.append(f'{m}: the picture changed ({off:.0f} of 255 on average), see work/regress/play/{m}.png')
        for line in sorted(set(b['console']) - set(a['console'])):
            found.append(f'{m}: new console message: {line}')
    return found


# --- command line ---------------------------------------------------------------------------------

# --- the script runtime ---------------------------------------------------------------------------

SCRIPT = Path(__file__).with_name('regress-script.lua')
SCRIPT_MAPS = ('they22', 'they21', 'asylum_entry_mark')


SETUP = ['sv_cheats 1', 'skill 1', 'rt_vsync 0', 'fps_max 1000', 'host_framerate 0.02', 'cl_inv_showcase 0', 'volume 0', 'MP3Volume 0']

# What someone does to a script while the game runs: (what the console shows before the edit, the script then)
WAITING = 'include("lib")\nstage("start", function()\n\tprint("NOW 0", twice(2))\n\twait(6)\n\t%s\nend)\n'
EDITS = [
    (None, WAITING % 'print("FAIL")'),
    ('NOW 0 4', WAITING % 'print("FAIL"'),
    ('the version from before goes on', WAITING % 'print("PASS goes on with the new version")\n\twait(1)\n\tprint("NOW 1")\n\twait(6)'),
    ('NOW 1', 'include("lib")\nstage("start", function()\n\tprint(random(5) and "PASS starts again")\n\tprint("NOW 2")\n\twait(30)\nend)\n'),
    ('NOW 2', ''),
]
EDITED = ["not reloaded, the version from before goes on", 'PASS goes on with the new version', '"start" was changed since it started', 'PASS starts again']


def play_lines(box, lines, timeout):
    (box / 'script.txt').write_text('\n'.join([*SETUP, *lines, 'quit']) + '\n')
    (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
    text, end = launch(box, ['-windowed', '-width', '640', '-height', '360', '-dev', '1', '-log', '+exec', 'regress.cfg'], timeout)
    return re.sub(r'\^\d', '', text), end


def script_edits(runtime, programs, here):
    box = sandbox('script-edits', runtime, programs)
    path, out = box / 'HungerRedux/maps' / here / 'script.lua', box / 'output.txt'
    path.parent.mkdir(exist_ok=True)
    (box / 'HungerRedux/scripts').mkdir(exist_ok=True)
    (box / 'HungerRedux/scripts/lib.lua').write_text('function twice(n) return n * 2 end\n')
    path.write_text(EDITS[0][1])
    out.unlink(missing_ok=True)
    with cf.ThreadPoolExecutor(1) as pool:
        game = pool.submit(play_lines, box, [f'map {here}', f'@waitmap {here}', '@wait 1200'], 60)
        for sign, new in EDITS[1:]:
            while not game.done() and not (out.exists() and sign in out.read_text(encoding='utf-8', errors='replace')):
                time.sleep(0.05)
            path.write_text(new)
        text, end = game.result()
    return [f'editing: was not printed: {w}' for w in EDITED if w not in text] + ([f'editing: {end}'] if end != 'ok' else []) \
        + (['editing: an old version went on'] if 'script: FAIL' in text else [])


def script(runtime, programs, maps):
    """tools/regress-script.lua checks itself. Needs no baseline."""
    here = SCRIPT_MAPS[0]
    if here not in maps:
        return {}, []
    with cf.ThreadPoolExecutor(2) as pool:
        both = [pool.submit(f, runtime, programs, here) for f in (script_checks, script_edits)]
        return {here: {}}, [p for b in both for p in b.result()]


def script_checks(runtime, programs, here):
    _, there, landmark = SCRIPT_MAPS
    source = SCRIPT.read_text(encoding='utf-8')
    box = sandbox('script', runtime, programs)
    for m in (here, there):
        (box / 'HungerRedux/maps' / m).mkdir(exist_ok=True)
        (box / 'HungerRedux/maps' / m / 'script.lua').write_text(source, encoding='utf-8')
    bad = [n for n in re.findall(r'^stage\("([^"]+)"', source, re.M) if n.startswith('bad ') or n == 'circle']
    lines = [f'map {here}', f'@waitmap {here}', '@wait 5', 'god', 'notarget', '@wait 450',
             'script_stage ambush', 'script_stage long', '@wait 40', 'script_info', 'save luacheck', '@wait 20', 'load luacheck',
             f'@waitmap {here}', '@wait 10', 'script_info', '@wait 250',
             *[f'script_stage "{b}"' for b in bad], '@wait 20', 'script_info',
             f'changelevel2 {there} {landmark}', '@wait 60', f'changelevel2 {here} {landmark}', '@wait 60', 'script_stage back', '@wait 20']
    text, end = play_lines(box, lines, 90)
    problems = [] if end == 'ok' else [f'the game closed badly: {end}']
    for name in dict.fromkeys(re.findall(r'check\("([^"]+)"', source)):
        passed, failed = text.count(f'PASS {name}\n'), text.count(f'FAIL {name}\n')
        if failed or passed != 1:
            problems.append(f'{name}: ' + ('failed' if failed else f'ran {passed} times instead of once'))
    for wanted in re.findall(r'^-- expect: (.+)$', source, re.M):
        if not re.search(re.escape(wanted).replace('LINE', r'\d+'), text):
            problems.append(f'was not printed: {wanted}')
    return problems


def compare_nothing(old, new):
    return []




# --- a map from Blender --------------------------------------------------------------------------
# tools/mesh-map-room.py makes the room. The second one is the same, 20000 units away.
# The third run is in that one, too, and watches sounds and effects.
ROOMS = {'regress-room': ('regress-room', 0), 'regress-room-far': ('regress-room-far', 20000), 'regress-room-effects': ('regress-room-far', 20000)}
BSP = 'they1'    # any original map
CRATE, ZOMBIE = ('script_run print("%s", pos("%s"))' % (n.upper(), n) for n in ('crate', 'zombie'))


def walk(label, place, frames, *more):
    """Put the player there (x, y, z, yaw), walk forward, look where they are."""
    return [('place', place), '@wait 5', '+forward', f'@wait {frames}', '-forward', *more, f'test_state {label}']


ROOM_STEPS = [
    'test_state start', CRATE, ZOMBIE,
    *walk('stairs', (10, -345, 40, 0), 100),
    *walk('slope', (14, -320, 40, 180), 25, '@wait 30'), '@wait 50', 'test_state slope_rest',
    *walk('steep', (-370, -320, 37, 180), 60),
    *walk('ladder', (376, -190, 37, 270), 100),
    ('place', (-320, 192, 40, 0)), '@wait 60', 'test_state water', '+jump', '@wait 60', '-jump', 'test_state swim',
    *walk('door', (460, 0, 37, 0), 110),
    *walk('push', (-60, 120, 37, 0), 55), CRATE,
    *walk('clip', (-120, 250, 37, 0), 40),
    *walk('pillar', (230, 170, 37, 0), 60),
    ('place', (250, -100, 37, 0)), '@wait 250', ZOMBIE, 'save regress', '@wait 10', 'load regress', '@waitmap', '@wait 20', 'test_state loaded',
]
def act(label, place, *steps):
    return [f'echo MARK_{label}', ('place', place), *steps]


FIRE = ['@wait 20', '+attack', '@wait 15', '-attack', '@wait 40']
EFFECT_STEPS = [
    'nav_use 0',        # else the zombie comes after the player and is not where the last action shoots
    's_trace 1', 'cl_fx_trace 1', 'script_run give("weapon_tommy")', '@wait 30', 'weapon_tommy', '@wait 60',
    *act('floor', (-200, -60, 340, 0), '@wait 100'),
    *act('crate', (20, 120, 340, 0), '@wait 100'),
    *act('pool', (-320, 192, 340, 0), '@wait 80'),
    *act('wall', (-100, -100, 37, 180), *FIRE),
    *act('shot_pool', (-160, 192, 37, '180 35'), *FIRE),
    *act('zombie', (300, 60, 37, '0 5'), '+attack', '@wait 100', '-attack', '@wait 60'),
    'echo MARK_editor', '@wait 10', 'rt_editor_toggle', '@wait 60', 'rt_editor_toggle', '@wait 10',
    'echo MARK_end',
]
EFFECTS_WANTED = {      # what the console should show after each action
    'floor': [r'SOUND player/pl_fallpain', r'SOUND player/pl_step'],
    'crate': [r'SOUND player/pl_fallpain', r'SOUND player/pl_step'],
    'pool': [r'FX splash 19680 20192 -\d+', r'SOUND water/body'],
    'wall': [r'FX tracer 194\d\d ', r'SOUND weapons/ump45'],
    'shot_pool': [r'FX splash 197\d\d 2019\d -\d+', r'SOUND water/bullet'],
    'editor': [r'Editor: starts with 3 lights'],
    'zombie': [r'FX tracer', r'FX blood 20\d\d\d ', r'SOUND weapons/bullet_hit'],
}


def effects(name, text):
    """Sounds and effects are made by the client, from messages of the server and from what it knows of the map."""
    parts = dict(re.findall(r'^MARK_(\w+)[^\n]*\n(.*?)(?=^MARK_)', text, re.M | re.S))
    return [f'{name}: no "{want}" after the action "{act}"' for act, wants in EFFECTS_WANTED.items() for want in wants
            if not re.search(want, parts.get(act, ''))]


ROOM_WANTED = [     # what should be true, with p[label] = x, y, z of the player
    ('stands on the floor', lambda p, w, c, z: abs(p['start'][2] - 36.031) < .01),
    ('climbs the stairs', lambda p, w, c, z: abs(p['stairs'][2] - 164.031) < .01),
    ('walks up 30 degrees', lambda p, w, c, z: p['slope'][2] > 80),
    ('stands still on it', lambda p, w, c, z: p['slope'] == p['slope_rest']),
    ('can not walk up 50 degrees', lambda p, w, c, z: p['steep'][2] < 80),
    ('climbs the ladder', lambda p, w, c, z: abs(p['ladder'][2] - 164.031) < .01),
    ('sinks in the pool', lambda p, w, c, z: w['water'] == 3 and p['water'][2] < -60),
    ('swims up', lambda p, w, c, z: p['swim'][2] > -20),
    ('opens the door and walks to the wall', lambda p, w, c, z: abs(p['door'][0] - 751.969) < .1),
    ('pushes the crate, straight', lambda p, w, c, z: c[1][0] > c[0][0] + 60 and abs(c[1][1] - c[0][1]) < 1 and abs(c[1][2] - c[0][2]) < 2),
    ('is stopped by the invisible wall', lambda p, w, c, z: abs(p['clip'][0] + 80.031) < .1),
    ('slides along the round pillar', lambda p, w, c, z: p['pillar'][0] > 270 and p['pillar'][1] < 155),
    ('the zombie comes', lambda p, w, c, z: abs(z[0][0] - z[1][0]) + abs(z[0][1] - z[1][1]) > 40),
    ('is in the same place after loading', lambda p, w, c, z: abs(p['loaded'][0] - 250) < 40 and abs(p['loaded'][2] - 36.031) < .1),
]


def switched(source, target):
    """The room with lamps that a trigger can switch."""
    data = source.read_bytes()
    size = int.from_bytes(data[12:16], 'little')
    g = json.loads(data[20:20 + size])
    lights = g['extensions']['KHR_lights_punctual']['lights']
    for n in g['nodes']:
        light = n.get('extensions', {}).get('KHR_lights_punctual')
        if light:
            if lights[light['light']]['type'] == 'directional':
                lights[light['light']]['intensity'] = 0.001
            else:
                n.setdefault('extras', {}).update(targetname='lamp', style='40')
    text = json.dumps(g).encode()
    text += b' ' * (-len(text) % 4)
    rest = data[20 + size:]
    target.write_bytes(data[:8] + (20 + len(text) + len(rest)).to_bytes(4, 'little') + len(text).to_bytes(4, 'little') + data[16:20] + text + rest)


def room(runtime, programs, maps):
    """A map made in Blender: everything to walk on, and once more far away from the middle of the world."""
    def one(name):
        box, (file, shift) = sandbox(name, runtime, programs), ROOMS[name]
        # opening the editor must not save anything. The baked light is made anew each time
        scenes = box / 'rt/scenes' / name
        assert not is_link(scenes)
        if scenes.exists():
            shutil.rmtree(scenes)
        folder = box / 'HungerRedux/maps' / name
        folder.mkdir(parents=True, exist_ok=True)
        if name.endswith('effects'):
            switched(Path(__file__).with_name(file + '.glb'), folder / 'world.glb')
        else:
            refresh(Path(__file__).with_name(file + '.glb'), folder / 'world.glb')
        (folder / 'script.lua').write_text('-- only here for script_run\n')
        lines = [f'map {name}', f'@waitmap {name}', '@wait 60']
        for step in EFFECT_STEPS if name.endswith('effects') else ROOM_STEPS:
            if step[0] == 'place':
                x, y, z, yaw = step[1]
                step = f'test_place {x + shift} {y + shift} {z} {yaw}'
            lines.append(step.replace('@waitmap', f'@waitmap {name}'))
        pictures = {}
        if name.endswith('effects'):
            lines += ['rt_sky 0', 'rt_sky_procedural 0', 'rt_volume_type 0']     # only the lamps
            for when in ('on', 'off', 'on_again'):
                pictures[when] = box / f'{when}.png'
                pictures[when].unlink(missing_ok=True)
                if when == 'on':
                    lines += ['vis_test 50000']
                lines += [*(['script_run fire("lamp")'] if when != 'on' else []), f'test_place {-200 + shift} {-60 + shift} 37 0', '@wait 60',
                          f'rt_bench_capture "{pictures[when].as_posix()}"', '@wait 5']
        if not name.endswith('effects'):
            # the renderer keeps the map: look at it, go to an original map, come back, open the editor
            refresh(runtime / f'HungerRedux/maps/{BSP}.bsp', box / f'HungerRedux/maps/{BSP}.bsp')
            for when, before in (('first', []), ('later', [f'map {BSP}', f'@waitmap {BSP}', '@wait 20', f'map {name}', f'@waitmap {name}',
                                                           '@wait 60', 'rt_editor_toggle', '@wait 30', 'rt_editor_toggle'])):
                pictures[when] = box / f'{when}.png'
                pictures[when].unlink(missing_ok=True)
                lines += [*before, f'test_place {-200 + shift} {-60 + shift} 37 0', '@wait 300',
                          f'test_place {-200 + shift} {-60 + shift} 37 0', '@wait 10', f'rt_bench_capture "{pictures[when].as_posix()}"', '@wait 5']
        text, end = play_lines(box, lines, 60)
        saved = [f.name for f in scenes.rglob('*') if f.is_file() and f.suffix != '.lightmap']
        if end != 'ok':
            return {}, [f'{name}: {end}']
        if name.endswith('effects'):
            from PIL import Image, ImageStat
            light = {k: round(ImageStat.Stat(Image.open(p).convert('L')).mean[0]) for k, p in pictures.items() if p.exists()}
            dark = len(light) == 3 and light['off'] * 2 < min(light['on'], light['on_again'])
            return {}, (effects(name, text) + [f'{name}: opening the editor saved {f}' for f in saved]
                        + ([] if (hidden := re.search(r'vis_test: .* ([\d.]+)% of the clear', text)) and float(hidden[1]) < 1
                           else [f'{name}: things in sight count as hidden: {hidden[0] if hidden else "vis_test did not run"}'])
                        + ([] if dark else [f'{name}: a trigger does not switch the lamps: brightness {light}']))
        p, w, c, z = {}, {}, [], []
        for line in text.splitlines():
            v = line.split()
            at = lambda i: (float(v[i]) - shift, float(v[i + 1]) - shift, float(v[i + 2]))
            if line.startswith('TEST') and v[3] == 'player':
                p[v[1]], w[v[1]] = at(5), int(v[v.index('water', 5) + 1])
            elif line.startswith('script: CRATE'):
                c.append(at(2))
            elif line.startswith('script: ZOMBIE'):
                z.append(at(2))
        found = []
        for what, test in ROOM_WANTED:
            try:
                fine = test(p, w, c, z)
            except (KeyError, IndexError):
                fine = False
            if not fine:
                found.append(f'{name}: not true: {what}')
        if 'The trigger works' not in text and re.search(r'^TEST door \S+ count trigger_once', text, re.M):
            found.append(f'{name}: the trigger did not work')
        found += [f'{name}: opening the editor saved {f}' for f in saved]
        found += [f'{name}: no picture ({when})' for when, path in pictures.items() if not path.exists()]
        return ({when: picture(path) for when, path in pictures.items() if path.exists()},
                found + ([f'    {p} {c} {z}'] if found else []))
    with cf.ThreadPoolExecutor(PLAY_WORKERS) as pool:
        results = dict(zip(ROOMS, pool.map(one, ROOMS)))
    return {n: r[0] for n, r in results.items()}, [f for r in results.values() for f in r[1]]


def compare_room(old, new):
    found = []
    for name, pictures in new.items():
        for when, b in pictures.items():
            # all four are of the same place
            a = old.get('regress-room', {}).get('first')
            off = sum(abs(x - y) for x, y in zip(a, b)) / len(b) if a else 255
            if off > 12:
                found.append(f'{name}: the picture changed ({off:.0f} of 255 on average), see work/regress/{name}/{when}.png')
    return found


# --- maps converted to .glb ------------------------------------------------------------------------

CONVERTED = ['they4', 'they5', 'they16', 'they30', 'they40']
JOINED = ['they4', 'they5']         # and these as one map, which plays under the name of the first


def questions(tool, part, baseline):
    """What was recorded in a map, for the place it has in a joined one. Only what lies in its part of that."""
    lines = []
    for l in baseline['collision']:
        w = l.split()
        if w[0] not in ('point', 'trace'):
            continue
        first = 1 if w[0] == 'point' else 3
        ends = [[float(v) for v in w[k:k + 3]] for k in ((1,) if w[0] == 'point' else (3, 6))]
        if w[0] == 'trace':             # up to where it was stopped
            t = float(w[9])
            ends = [[a + (b - a) * f for a, b in zip(*ends)] for f in (0, t / 3, t * 2 / 3, t * 0.98)]
        if not part.own(ends).all():
            continue
        for k in range(first, first + 3 * (1 if w[0] == 'point' else 2)):
            w[k] = f'{float(w[k]) + part.offset[(k - first) % 3]:.3f}'
        lines.append(' '.join(w))
    return lines


def convert(runtime, programs, maps):
    """How much a converted map is like its original: asked what was recorded there"""
    sys.path.insert(0, str(Path(__file__).parent))
    spec = importlib.util.spec_from_file_location('bsp_to_glb', Path(__file__).with_name('bsp-to-glb.py'))
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    wads = tool.Wads([runtime / 'HungerRedux', runtime / 'valve'])
    baseline = json.loads((BASELINE / 'world.json').read_text(encoding='utf-8'))
    maps = [m for m in CONVERTED if m in maps and m in baseline]
    ask, files, joined = {}, {}, {}
    for m in maps:
        c = tool.Converter(runtime, m, wads)
        glb = c.run()
        files[m] = SANDBOX / f'converted/{m}.glb'
        glb.write(files[m])
        # brush models have other numbers now
        ask[m] = [re.sub(r'^(brush) (\S+)', lambda w: f'{w[1]} {c.numbers[w[2]]}', l) for l in baseline[m]['collision']
                  if not l.startswith('brush ') or l.split()[1] in c.numbers]
    if set(JOINED) <= set(maps):
        j, m = tool.Joiner(runtime, JOINED, wads), JOINED[0]
        joined[m] = SANDBOX / f'converted/{"+".join(JOINED)}.glb'
        j.run().write(joined[m])
        both = [l for p in j.parts for l in questions(tool, p, baseline[p.map])]
    jobs = [(maps, ask, 'convert', files)] + ([([JOINED[0]], {JOINED[0]: both}, 'join', joined)] if joined else [])
    results, problems = {}, []
    with cf.ThreadPoolExecutor(2) as pool:
        for job, (found, wrong) in zip(jobs, pool.map(lambda j: world(runtime, programs, *j), jobs)):
            problems += wrong
            for m, new in found.items():
                results['+'.join(JOINED) if job[2] == 'join' else m] = likeness(job[1][m], new, [baseline[p] for p in (JOINED if job[2] == 'join' else [m])])
    return results, problems


def likeness(asked, new, before):
    same, count = Counter(), Counter()
    for a, b in zip(asked, new['collision']):
        a, b = a.split(), b.split()
        kind = a[0] + (' ' + a[2] if a[0] != 'point' else '')
        if a[-1] == '-6' or a[0] == 'trace' and a[10][2] == '1':
            kind += ' in the sky'       # solid in a .glb, open in a .bsp
        count[kind] += 1
        if a[0] == 'point':
            same[kind] += a[-1] == b[-1]
        else:
            length = sum((float(a[i]) - float(a[i + 3])) ** 2 for i in (3, 4, 5)) ** 0.5
            same[kind] += abs(float(a[9]) - float(b[9])) * length <= 2
    return {'same': {k: round(100 * same[k] / n, 1) for k, n in count.items()},
            'asked': sum(count.values()),
            'ent': dict(Counter(l.split()[1] for l in new['ent'])),
            'console': sorted(set(new['console']).difference(*(b['console'] for b in before)))}


PROJECTS = ['they4', 'they5']       # one at a time, so that each stays in its place


def blender(runtime, programs, maps):
    """The same for a map that became a Blender project and was written back from there"""
    sys.path.insert(0, str(Path(__file__).parent))
    import blender_map
    maps = [m for m in PROJECTS if m in maps]
    files, ask = {}, {}
    baseline = json.loads((BASELINE / 'world.json').read_text(encoding='utf-8'))
    (SANDBOX / 'converted').mkdir(parents=True, exist_ok=True)
    for m in maps:
        project = SANDBOX / f'converted/{m}.blend'
        blender_map.build(runtime, [m], project)
        files[m] = SANDBOX / f'converted/{m} from blender.glb'
        blender_map.export(project, files[m])
        ask[m] = [l for l in baseline[m]['collision'] if not l.startswith('brush ')]    # they are numbered differently now
    found, problems = world(runtime, programs, maps, ask, 'blender', files)
    return {m: likeness(ask[m], new, [baseline[m]]) for m, new in found.items()}, problems


def compare_convert(old, new):
    found = []
    for m, b in new.items():
        a = old.get(m)
        if not a:
            found.append(f'{m}: not in the baseline')
            continue
        for c in sorted(a['ent'].keys() | b['ent'].keys()):
            if a['ent'].get(c, 0) != b['ent'].get(c, 0):
                found.append(f'{m}: {b["ent"].get(c, 0)} {c}, there were {a["ent"].get(c, 0)}')
        for k, v in a['same'].items():
            if b['same'].get(k, 0) < v - 1.5:
                found.append(f'{m}: {k}: {b["same"].get(k, 0)}% as in the original, it was {v}%')
        for line in sorted(set(b['console']) - set(a['console'])):
            found.append(f'{m}: new console message: {line}')
    return found


# --- the map editor --------------------------------------------------------------------------------
# Two of the rooms in one map: one is moved, they are connected, and everything is done with a map that runs.

EDIT_MAP = 'regress-edit'
FAR = (2400, 0, 64)     # where the second room goes
THROUGH = [('place', (700, 0, 37, 0)), '@wait 5', '+forward', '@wait 400', '-forward']
CONNECT = ['map_edit hover 700 0 40 1 0 0', 'map_edit choose', f'map_edit hover {FAR[0] - 100} -100 {FAR[2] + 40} -1 0 0', 'map_edit choose', '@wait 5']
EDIT_STEPS = [
    'map_edit holes', 'map_edit close all', 'map_edit holes', '@wait 5',
    # dragged, a little in every frame
    *[s for k in range(1, 33) for s in (f'map_edit zone east {FAR[0] * k / 32} 0 {FAR[2] * k / 32}', '@wait 1')], 'map_edit done moved',
    ('place', (FAR[0] - 200, -60, FAR[2] + 40, 0)), '@wait 40', 'test_state moved', 'echo MARK_moved', 'script_run print("CRATE", pos("crate"))',
    *THROUGH, 'test_state closed',
    'echo MARK_tunnel', *CONNECT, 'map_edit holes', *THROUGH, 'test_state open',
    'map_edit undo', '@wait 5', *THROUGH, 'test_state undone',
    'map_edit redo', '@wait 5', *THROUGH, 'test_state redone',
    'map_edit way 0 add 0 1200 40 20', 'map_edit way 0 point 0 1200 120 -40', 'map_edit done bend', 'map_edit way 0 water 1', 'map_edit way 0 level 60', 'map_edit done level',
    ('place', (1200, 120, 0, 0)), '@wait 20', 'test_state bend', 'map_edit holes',
    'echo MARK_before', 'map_edit status', 'echo MARK_reload', 'map_edit export', 'save regress', '@wait 10', 'load regress', '@waitmap', '@wait 20', 'test_state loaded',
    'restart', '@wait 5', '@waitmap', '@wait 20', 'echo MARK_after', 'map_edit status', 'echo MARK_end', 'map_edit holes',
    ('place', (1200, 120, 0, 0)), '@wait 20', 'test_state again', 'map_edit finish', '@wait 30', 'test_state finished',
]
EXPORT_STEPS = [('place', (1200, 120, 0, 0)), '@wait 20', 'test_state bend', ('place', (FAR[0] - 200, -60, FAR[2] + 40, 0)), '@wait 40', 'test_state moved']
EDIT_WANTED = [
    ('the player stands in the room that was moved', lambda p, w: abs(p['moved'][2] - 100.031) < .01),
    ('the wall is closed first', lambda p, w: abs(p['closed'][0] - 751.969) < .1),
    ('the tunnel leads into the other room', lambda p, w: p['open'][0] > FAR[0] - 400 and p['open'][2] > 90),
    ('undo closes the wall', lambda p, w: abs(p['undone'][0] - 751.969) < .1),
    ('redo opens it', lambda p, w: p['redone'][0] > FAR[0] - 400),
    ('there is water in the bend', lambda p, w: w['bend'] >= 2 and p['bend'][2] < 20),
    ('a saved game is loaded', lambda p, w: abs(p['loaded'][0] - p['bend'][0]) < 40),
    ('all is there after a restart', lambda p, w: w['again'] >= 2),
    ('and with the real light', lambda p, w: w['finished'] >= 2),
]


def with_hole(source, target, place):
    """A copy of a .glb without the triangle of the world that is the nearest to this place"""
    import numpy as np
    data = bytearray(source.read_bytes())
    size = int.from_bytes(data[12:16], 'little')
    g = json.loads(data[20:20 + size])

    def values(number, kind, width):
        a = g['accessors'][number]
        start = 28 + size + g['bufferViews'][a['bufferView']].get('byteOffset', 0) + a.get('byteOffset', 0)
        return start, np.frombuffer(bytes(data[start:start + a['count'] * width * np.dtype(kind).itemsize]), kind)
    best = None
    for n in g['nodes']:
        if 'mesh' not in n or n.get('extras', {}).get('classname', 'worldspawn') != 'worldspawn' or 'translation' in n:
            continue
        for part in g['meshes'][n['mesh']]['primitives']:
            points = values(part['attributes']['POSITION'], '<f4', 3)[1].reshape(-1, 3)[:, (2, 0, 1)] / 0.0254
            kind = {5123: '<u2', 5125: '<u4'}[g['accessors'][part['indices']]['componentType']]
            start, corners = values(part['indices'], kind, 1)
            away = np.linalg.norm(points[corners.reshape(-1, 3)].mean(1) - np.array(place), axis=1)
            k = int(away.argmin())
            if best is None or away[k] < best[0]:
                best = away[k], start + k * 3 * corners.itemsize, np.repeat(corners[k * 3], 3).tobytes()
    data[best[1]:best[1] + len(best[2])] = best[2]
    target.write_bytes(data)


# Things of the library in the same map: placed, moved with their area, saved, undone. The library is made here
THINGS_MAP = EDIT_MAP + '-things'
LANE = [('place', (0, -100, 37, 0)), '@wait 5', '+forward', '@wait 120', '-forward']     # a table stands in the way
DOWN = 'map_edit at %g %g 60 0 0 -1 8'
THINGS_STEPS = [
    *LANE, 'test_state free', 'echo MARK_library', 'map_edit assets', 'echo MARK_placing',
    # the grid is 8: 203 becomes 200
    'map_edit place furniture/table', DOWN % (203, -101), 'map_edit turn 90', 'map_edit put', 'map_edit cancel', *LANE, 'test_state blocked',
    'map_edit undo', '@wait 2', *LANE, 'test_state undone', 'map_edit redo', '@wait 2', *LANE, 'test_state redone',
    # on top of the table, against a wall, under it
    'map_edit place containers/box', DOWN % (200, -100), 'map_edit put', 'map_edit cancel', 'test_state box',
    'map_edit place signs/plate', 'map_edit at 0 -100 80 1 0 0 8', 'map_edit put', 'map_edit cancel',
    'echo MARK_placed', 'map_edit status', 'echo MARK_more',
    'map_edit prop 1 copy', DOWN % (100, 100), 'map_edit put', 'map_edit cancel', 'test_state copied',
    'map_edit prop 1 move 200 -100 80', '@wait 2', 'map_edit prop 1 move 200 -100 90', '@wait 2', 'map_edit done moved', 'map_edit prop 1 key health 77', 'map_edit prop 2 turn 15',
    'map_edit prop 3 delete', 'test_state deleted', 'map_edit undo', 'test_state back', 'map_edit redo', 'echo MARK_changed', 'map_edit status', 'echo MARK_light',
    # a lamp, seen from the same place without it
    ('place', (0, 150, 37, 180)), '@wait 150', 'shot dark', 'map_edit prop add lamps/lamp -80 150 0', '@wait 150', 'shot lit', 'map_edit undo', '@wait 200', 'shot dark again', 'map_edit redo',
    'map_edit finish', '@wait 150', 'shot baked',
    # own files, and something of the map
    'echo MARK_own', 'map_edit import "Own Lamp.glb" "lamps/Own Lamp" floor', 'map_edit import nothing.glb other/nothing floor', 'map_edit prop add lamps/own_lamp 100 100 0 45',
    'map_edit take 20 120 200 0 0 -1', 'map_edit save containers/crate floor', 'map_edit prop add containers/crate -100 100 0', 'test_state own', 'map_edit assets',
    'echo MARK_zone', 'map_edit zone west 0 0 64', 'map_edit zone west 0 0 128', 'map_edit done moved', ('place', (0, -100, 165, 0)), *LANE[1:], 'test_state zone', 'map_edit zone west 0 0 0', 'map_edit done moved',
    'echo MARK_before', 'map_edit status', 'echo MARK_reload', 'map_edit export', 'save regress', '@wait 10', 'load regress', '@waitmap', '@wait 20', 'test_state loaded', 'map_edit prop 1 turn 90', 'test_state turned', 'map_edit undo',
    'restart', '@wait 5', '@waitmap', '@wait 20', 'echo MARK_after', 'map_edit status', 'echo MARK_end', 'test_state again', *LANE, 'test_state solid',
]
THINGS_WRITTEN = ['test_state again', *LANE, 'test_state solid']


def small_glb(target, color, low, high, light=None, **extras):
    """A box as a .glb, in units of the game"""
    data, corners = b'', [[(high if i >> k & 1 else low)[k] for k in range(3)] for i in range(8)]
    points = [corners[i] for a, b, c, d in ((0, 4, 6, 2), (1, 3, 7, 5), (0, 1, 5, 4), (2, 6, 7, 3), (0, 2, 3, 1), (4, 5, 7, 6)) for i in (a, b, c, a, c, d)]
    flat = [v * 0.0254 for p in points for v in (p[1], p[2], p[0])]
    data = struct.pack(f'<{len(flat)}f', *flat)
    g = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0, **({'extras': extras} if extras else {})}],
         'meshes': [{'primitives': [{'attributes': {'POSITION': 0}, 'material': 0}]}],
         'materials': [{'name': target.stem, 'pbrMetallicRoughness': {'baseColorFactor': color, 'metallicFactor': 0}}],
         'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': len(points), 'type': 'VEC3', 'min': [min(flat[k::3]) for k in range(3)], 'max': [max(flat[k::3]) for k in range(3)]}],
         'bufferViews': [{'buffer': 0, 'byteLength': len(data)}], 'buffers': [{'byteLength': len(data)}]}
    if light:
        g['nodes'].append({'translation': [light[1] * 0.0254, light[2] * 0.0254, light[0] * 0.0254], 'extensions': {'KHR_lights_punctual': {'light': 0}}})
        g['scenes'][0]['nodes'].append(1)
        g['extensionsUsed'] = ['KHR_lights_punctual']
        g['extensions'] = {'KHR_lights_punctual': {'lights': [{'type': 'point', 'color': [1, 1, 1], 'intensity': light[3]}]}}
    text = json.dumps(g).encode()
    text += b' ' * (-len(text) % 4)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(struct.pack('<4sIIII', b'glTF', 2, 28 + len(text) + len(data), len(text), 0x4E4F534A) + text + struct.pack('<II', len(data), 0x004E4942) + data)


def small_library(folder):
    shutil.rmtree(folder, ignore_errors=True)
    for name, color, low, high, facts in (
            ('furniture/table', [.5, .3, .1, 1], (-32, -16, 0), (32, 16, 48), {}),
            ('containers/box', [.6, .5, .3, 1], (-8, -8, 0), (8, 8, 16), {'class': 'func_breakable', 'keys': {'health': '20', 'material': '1'}}),
            ('signs/plate', [.2, .5, .8, 1], (-1, -16, 0), (1, 16, 16), {'on': 'wall'}),
            ('lamps/lamp', [.9, .9, .8, 1], (-4, -4, 0), (4, 4, 40), {'solid': 0, 'lights': [{'at': [0, 0, 60], 'color': [255, 160, 60], 'strength': 4000, 'radius': 2}]})):
        small_glb(folder / f'{name}.glb', color, low, high)
        (folder / f'{name}.json').write_text(json.dumps({'mins': low, 'maxs': high, **facts}))
    small_glb(folder / 'import/Own Lamp.glb', [1, 0, 0, 1], (100, 100, 100), (110, 110, 130), (105, 105, 135, 100))


def edited(runtime, programs, maps):
    """A map that is changed while it runs. Needs no baseline."""
    with cf.ThreadPoolExecutor(2) as pool:
        parts = [pool.submit(f, runtime, programs) for f in (edited_shapes, edited_things, edited_objects)]
        return {EDIT_MAP: {}}, [line for p in parts for line in p.result()]


def edit_box(name, runtime, programs):
    """Two of the rooms as one map in a folder of its own. Returns it, and what plays steps there"""
    room_file = Path(__file__).with_name('regress-room.glb')
    box = sandbox(name, runtime, programs)
    folder = box / 'HungerRedux/maps' / name
    shutil.rmtree(folder, ignore_errors=True)
    (folder / 'source').mkdir(parents=True)
    for n in ('west', 'east'):
        shutil.copy2(room_file, folder / f'source/{n}.glb')
    zones = [{'name': n, 'file': n + '.glb', 'offset': o} for n, o in (('west', [0, 0, 0]), ('east', [0, 6000, 0]))]
    (folder / 'source/map.json').write_text(json.dumps({'format': 1, 'zones': zones, 'ways': [], 'patches': []}))
    (folder / 'script.lua').write_text('-- only here for script_run\n')

    def play_steps(name, steps):
        lines = [f'map {name}', f'@waitmap {name}', '@wait 30', 'god', 'notarget']
        for step in steps:
            if step[0] == 'place':
                step = 'test_place %g %g %g %s' % step[1]
            if step.startswith('shot '):
                lines += [f'rt_bench_capture "{(box / step[5:]).as_posix()}.png"', '@wait 5']
                continue
            lines.append(step.replace('@waitmap', f'@waitmap {name}'))
        text, end = play_lines(box, lines, 80)
        states = {}
        for v in (l.split() for l in text.splitlines() if l.startswith('TEST')):
            s = states.setdefault(v[1], {'count': {}})
            if v[3] == 'player':
                s['at'], s['water'] = tuple(float(x) for x in v[5:8]), int(v[v.index('water', 5) + 1])
            elif v[3] == 'count':
                s['count'][v[4]] = int(v[5])
        parts = dict(re.findall(r'^MARK_(\w+)[^\n]*\n(.*?)(?=^MARK_)', text, re.M | re.S))
        return text, end, states, parts
    return box, folder, play_steps


def edited_things(runtime, programs):
    box, folder, play_steps = edit_box(THINGS_MAP, runtime, programs)
    small_library(box / 'HungerRedux/assets')
    for f in box.glob('*.png'):
        f.unlink()
    text, end, s, parts = play_steps(THINGS_MAP, THINGS_STEPS)
    (box / 'things.txt').write_text(text, encoding='utf-8')
    if end != 'ok':
        return [f'things: the game closed badly: {end}']
    found = []

    def check(what, test):
        try:
            good = test()
        except (KeyError, IndexError, AttributeError, OSError) as e:
            good, what = False, f'{what} ({e!r})'
        if not good:
            found.append(f'things: not true: {what}')

    def lines(part):
        return re.findall(r'^ thing \d+ (.*)', parts[part], re.M)

    def boxes(state):
        return s[state]['count'].get('func_breakable', 0)

    def light(name):
        # its color: how bright the picture is changes slowly, as the eye gets used to it
        from PIL import Image, ImageStat
        with Image.open(box / f'{name}.png') as image:
            red, _, blue = ImageStat.Stat(image.convert('RGB')).mean
        return red / blue
    x = lambda state: s[state]['at'][0]
    stopped = 200 - 16 - 16     # half of the turned table, half of the player
    check('the library is listed', lambda: re.search(r'^4 things', parts['library'], re.M) and 'lamps/lamp: world, with light' in parts['library'])
    check('pictures of it were made', lambda: (box / 'HungerRedux/assets/furniture/table.png').exists())
    check('nothing is in the way at first', lambda: x('free') > 400)
    check('the table stops the player', lambda: abs(x('blocked') - stopped) < 1)
    check('undo takes it away', lambda: x('undone') > 400)
    check('redo brings it back', lambda: abs(x('redone') - stopped) < 1)
    check('on the grid, on the table, at the wall', lambda: lines('placed')[:2] == ['furniture/table: world at 200 -104 0, turned 90, zone west', 'containers/box: func_breakable at 200 -104 48, turned 0, zone west']
          and re.match(r'signs/plate: world at \S+ -104 72, turned 180, zone west', lines('placed')[2]))
    check('the box is an entity', lambda: boxes('box') == boxes('redone') + 1)
    check('copied, deleted, undone', lambda: [boxes(k) - boxes('box') for k in ('copied', 'deleted', 'back')] == [1, 0, 1])
    check('moved, turned, with a key', lambda: 'at 200 -100 90, turned 0, zone west, health=77;' in lines('changed')[1] and 'turned 195' in lines('changed')[2])
    check('the lamp is light', lambda: light('lit') > light('dark') + .1 and abs(light('dark again') - light('dark')) < .03 and light('baked') > light('dark') + .1)
    check('an own file is added with its light', lambda: 'added as lamps/own_lamp' in parts['own'] and 'lamps/own_lamp: world, with light' in parts['own'] and 'nothing.glb: there is no such file' in parts['own'])
    check('something of the map is saved', lambda: 'saved as containers/crate' in parts['own'] and json.loads((box / 'HungerRedux/assets/containers/crate.json').read_text())['class'].startswith('func_'))
    check('things move with their area', lambda: abs(x('zone') - stopped) < 1 and s['zone']['at'][2] > 120)
    check('a saved game has them', lambda: s['loaded']['count'] == s['own']['count'])
    check('and they can be changed there', lambda: s['turned']['count'] == s['own']['count'])
    check('all is there after a restart', lambda: len(lines('before')) == 6 and lines('before') == lines('after') and boxes('again') == boxes('own'))
    check('and solid', lambda: abs(x('solid') - stopped) < 1)

    name = THINGS_MAP + '-written'
    other = folder.with_name(name)
    shutil.rmtree(other, ignore_errors=True)
    other.mkdir()
    shutil.copy2(folder / 'world.glb', other / 'world.glb')
    text, end, q, _ = play_steps(name, THINGS_WRITTEN)
    check(f'the written map has them, too ({end})', lambda: end == 'ok' and abs(q['solid']['at'][0] - stopped) < 1 and q['again']['count'].get('func_breakable') == boxes('again'))
    return found


# What stands in the file itself is picked by a click, moved, turned, removed, copied
OBJECTS_MAP = EDIT_MAP + '-objects'
PILLAR = [('place', (0, 176, 37, 0)), '@wait 5', '+forward', '@wait 90', '-forward']
CLEAR = [('place', (60, -200, 37, 0)), '@wait 5', '+forward', '@wait 90', '-forward']
CRATE_Z = 20      # it fell down
OBJECTS_STEPS = [
    *PILLAR, 'test_state first', 'map_edit object pick 0 176 60 1 0 0',
    'map_edit object shift 60 -376 0', 'map_edit done moved', *PILLAR, 'test_state gone_there', *CLEAR, 'test_state is_here',
    'map_edit object turn 0 45 0', 'map_edit done turned', *CLEAR, 'test_state turned', 'echo MARK_pillar', 'map_edit status',
    'map_edit undo', 'map_edit undo', '@wait 2', *PILLAR, 'test_state undone', 'map_edit redo', 'map_edit redo', '@wait 2', *CLEAR, 'test_state redone',
    'map_edit object select "round pillar"', 'map_edit object delete', ('place', (200, 176, 37, 0)), '@wait 5', '+forward', '@wait 90', '-forward', 'test_state removed',
    'map_edit object pick 20 0 20 0 1 0', 'map_edit object shift 0 0 100', 'map_edit object turn 0 0 90', 'map_edit done crate',
    'map_edit object select zombie', 'map_edit object shift -100 0 0', 'map_edit object turn 0 90 0', 'map_edit done zombie',
    'map_edit object select "hall lamp"', 'map_edit object shift 0 0 -50', 'map_edit done lamp',
    'map_edit object select "slope 30"', 'map_edit object shift 0 0 7', 'map_edit object reset',
    'map_edit object select "step 0"', 'map_edit object copy', '@wait 5', 'map_edit at 100 -100 60 0 0 -1 8', 'map_edit put', 'map_edit cancel',
    'echo MARK_before', 'map_edit status', 'save regress', '@wait 10', 'load regress', '@waitmap', '@wait 20', *CLEAR, 'test_state loaded',
    'restart', '@wait 5', '@waitmap', '@wait 20', 'echo MARK_after', 'map_edit status', 'echo MARK_end', *CLEAR, 'test_state again', *PILLAR, 'test_state free',
    # the crate goes round the pillar by a quarter, then both go up
    'map_edit object select pillar', f'map_edit object pick 20 0 {CRATE_Z} 0 1 0 more', 'map_edit object turn 0 135 0', 'map_edit object shift 60 -376 10', 'map_edit done two', 'echo MARK_two', 'map_edit status', 'echo MARK_end', 'map_edit undo',
    'map_edit object select pillar', 'map_edit object reset', *PILLAR, 'test_state back', 'echo MARK_reset', 'map_edit status', 'echo MARK_end',
]


def edited_objects(runtime, programs):
    box, folder, play_steps = edit_box(OBJECTS_MAP, runtime, programs)
    shutil.rmtree(box / 'HungerRedux/assets', ignore_errors=True)
    text, end, s, parts = play_steps(OBJECTS_MAP, OBJECTS_STEPS)
    (box / 'objects.txt').write_text(text, encoding='utf-8')
    if end != 'ok':
        return [f'objects: the game closed badly: {end}']
    found = []

    def check(what, test):
        try:
            good = test()
        except (KeyError, IndexError, AttributeError, OSError, ValueError) as e:
            good, what = False, f'{what} ({e!r})'
        if not good:
            found.append(f'objects: not true: {what}')

    def lines(part):
        return re.findall(r'^ object (.*)', parts[part], re.M)

    def near(state, x):
        return abs(s[state]['at'][0] - x) < 1
    check('the pillar is in the way', lambda: near('first', 112))
    check('then not any more', lambda: s['gone_there']['at'][0] > 130 and s['free']['at'][0] > 130)
    check('it is where it was moved to', lambda: near('is_here', 172))
    check('and turned', lambda: near('turned', 165.4) and lines('pillar') == ['west/pillar: turned 0 45 0, box 181.4 -222.6 0.0 to 226.6 -177.4 384.0'])
    check('undo and redo', lambda: near('undone', 112) and near('redone', 165.4))
    check('a removed one is gone', lambda: s['removed']['at'][0] > 280)
    check('all that was changed is listed', lambda: [l.split(':')[0] for l in lines('before')] == ['west/pillar', 'west/round pillar', 'west/crate', 'west/zombie', 'west/hall lamp'])
    check('the copy is a thing', lambda: 'copies/step_0: world' in parts['before'])
    check('a saved game has it', lambda: near('loaded', 165.4))
    check('all is the same after a restart', lambda: near('again', 165.4) and [l for l in lines('before') if 'zombie' not in l] == [l for l in lines('after') if 'zombie' not in l])
    check('two at once', lambda: lines('two')[0] == 'west/pillar: turned 0 135 0, box 181.4 -222.6 10.0 to 226.6 -177.4 394.0'
          and re.match(r'west/crate: .* box -?\S+ -4\d\d\.\d', lines('two')[2]) and 'west/pillar: turned 0 45 0' in parts['reset'] + parts['after'])
    check('back where it was', lambda: near('back', 112) and not any('/pillar' in l for l in lines('reset')))
    return found


def edited_shapes(runtime, programs):
    box, folder, play_steps = edit_box(EDIT_MAP, runtime, programs)
    with_hole(folder / 'source/east.glb', folder / 'source/west.glb', (640, -100, 60))

    def places(states):
        return {k: v['at'] for k, v in states.items()}, {k: v['water'] for k, v in states.items()}

    text, end, states, parts = play_steps(EDIT_MAP, EDIT_STEPS)
    p, w = places(states)
    if end != 'ok':
        return [f'the game closed badly: {end}']
    found = []

    def fine(test, *values):
        try:
            return test(*values)
        except (KeyError, IndexError):
            return False
    found += [f'not true: {what}' for what, test in EDIT_WANTED if not fine(test, p, w)]
    said = re.findall(r'^Map: (no holes|\d+ holes? found)', text, re.M)
    if said != ['1 holes found'] + ['no holes'] * 4:
        found.append(f'holes: {said}')
    state = [re.findall(r'^ (?:zone|tunnel) .*', parts.get(k, ''), re.M) for k in ('before', 'after')]
    if len(state[0]) != 3 or state[0] != state[1]:
        found.append(f'the map is another one after a restart: {state}')
    crate = re.search(r'CRATE\s+(\S+)', parts.get('moved', ''))
    if not crate:
        found.append('no crate')
    if not (folder / 'world.glb').exists():
        return found + ['world.glb was not written']

    # what is written plays without the editor
    name = EDIT_MAP + '-written'
    other = box / 'HungerRedux/maps' / name
    shutil.rmtree(other, ignore_errors=True)
    other.mkdir()
    shutil.copy2(folder / 'world.glb', other / 'world.glb')
    text, end, states, _ = play_steps(name, EXPORT_STEPS)
    q, v = places(states)
    if end != 'ok':
        found.append(f'the written map: {end}')
    elif not fine(lambda: v['bend'] >= 2 and abs(q['moved'][2] - p['moved'][2]) < .1):
        found.append(f'the written map is another one: {q} {v}')
    return found + ([f'    {p} {w}'] if found else [])


CHECKS = {'script': (script, compare_nothing), 'room': (room, compare_room), 'edit': (edited, compare_nothing), 'world': (world, compare_world), 'convert': (convert, compare_convert), 'blender': (blender, compare_convert), 'play': (play, compare_play)}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('checks', nargs='*', metavar='check', help='script, room, edit, world, convert, blender, play (default: all)')
    ap.add_argument('--maps', help='only these, separated by commas')
    ap.add_argument('--runtime', type=Path, default=ROOT / STATE['runtime'])
    ap.add_argument('--built', action='store_true', help='use what was built last, not the deployed files')
    ap.add_argument('--accept', action='store_true', help='save the results as the new baseline')
    args = ap.parse_args()
    if set(args.checks) - CHECKS.keys():
        ap.error('the checks are: ' + ', '.join(CHECKS))
    maps = sorted(p.stem.lower() for p in (args.runtime / 'HungerRedux/maps').glob('*.bsp') if p.stem != 'menu')
    chosen = sorted(set(args.maps.lower().split(',')) & set(maps)) if args.maps else maps
    if not chosen:
        ap.error('no such map')
    programs, failed = binaries(args.runtime, args.built), False
    if args.built:
        global with_extra
        with_extra = True
        print('testing the build of', programs['rt_bin/xash.dll'].parents[4].name)

    if not args.checks:        # is anything missing from an item or a weapon? No window needed
        import new_item
        failed |= bool(new_item.check())

    for name in args.checks or CHECKS:
        run, compare = CHECKS[name]
        started, path = time.time(), BASELINE / f'{name}.json'
        old = json.loads(path.read_text(encoding='utf-8')) if path.exists() else {}
        new, problems = run(args.runtime, programs, chosen)
        if args.accept:
            if problems:
                print('\n'.join(problems))
                raise SystemExit('Not saved: a baseline needs a run without failures.')
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(json.dumps({**old, **new}, indent=0, sort_keys=True), encoding='utf-8')
            print(f'{name}: {len(new)} maps saved as the baseline, {time.time() - started:.0f} s')
            continue
        found = problems + compare({m: v for m, v in old.items() if m in chosen or m in ROOMS or '+' in m}, new)
        failed |= bool(found)
        print(f'{name}: {len(new)} of {len(chosen)} maps ran, {time.time() - started:.0f} s, '
              + (f'{sum(not f.startswith("    ") for f in found)} differences' if found else 'no differences'))
        print('\n'.join('  ' + f for f in found[:80]))
        if len(found) > 80:
            print(f'  and {len(found) - 80} more lines')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
