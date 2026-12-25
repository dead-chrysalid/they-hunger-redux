"""How well do monsters find their way? Without graphics.

    python tools/nav_check.py make [map ...]                world.nav for work/maps/<map>/baked, as `mega.py nav` does
    python tools/nav_check.py slopes [map ...]              steps on slopes that the engine refuses
    python tools/nav_check.py ways [map ...]                test monsters walk to random places, with nodes and with the navmesh
    python tools/nav_check.py hunt [map ...]                real monsters (--kind) after a player, with nodes and with the navmesh
    python tools/nav_check.py way "size x y z x y z" [map]  one of them, step by step
    python tools/nav_check.py hunter "x y z x y z" [map]    one of them, step by step
    python tools/nav_check.py run "command" [map ...]       any console command of the game

The answers are printed, the whole output is work/maps/<map>/nav.log. See docs/navmesh-progress.md.
"""
import argparse
import re
import shutil
import sys
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mega as M                # noqa: E402
import regress as R             # noqa: E402

BIG = ('episode1', 'episode2', 'episode3a', 'episode3b', 'finale')
local = threading.local()
REGION = []


def launch(box, args, timeout, graphics=True, until=()):
    """In place of the window that mega.py would open: the server alone"""
    (box / 'HungerRedux/regress.cfg').write_text('sv_cheats 1\nsys_ticrate 100\n' + '\n'.join(local.lines) + '\n')
    return R.started_in(box, ['-dedicated', '-dev', '1', '+maxplayers', '1', '+map', local.map, '+exec', 'regress.cfg'], timeout, until)


def ask(name, lines, until, timeout=90, box='nav'):
    local.map, local.lines = name, [*REGION, *lines]
    text, end = M.run(M.Map(name), box, [], timeout=timeout, until=until)
    return end, text


def make(m):
    """world.nav of this version of the map, for the folder where the baked light is"""
    here = R.SANDBOX / f'{m.name}-nav/HungerRedux/maps/{m.name}/world.nav'
    before = R.launch, R.SILENCE
    R.launch, R.SILENCE = launch, 900
    try:
        end, text = ask(m.name, ['nav_wait'], ('TEST nav',), 240)
    finally:
        R.launch, R.SILENCE = before
    print(m.name, end, *[l for l in text.splitlines() if l.startswith('TEST nav') or 'places in' in l], sep='\n  ')
    if 'TEST nav: ready' not in text or not here.exists():
        return False
    (m.out / 'baked').mkdir(parents=True, exist_ok=True)
    shutil.copy2(here, m.out / 'baked/world.nav')
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('make', 'slopes', 'ways', 'way', 'hunt', 'hunter', 'run'))
    ap.add_argument('maps', nargs='*')
    ap.add_argument('--places', type=int, default=20000)
    ap.add_argument('--pairs', type=int, default=200)
    ap.add_argument('--nodes', action='store_true', help='way: without the navmesh')
    ap.add_argument('--distance', type=int, default=1200)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--region', help='only there: "x0 y0 x1 y1"')
    ap.add_argument('--kind', default='monster_zombie')
    ap.add_argument('--until', default='TEST done')
    ap.add_argument('--timeout', type=int, default=90, help='seconds for each map')
    a = ap.parse_args()
    R.launch, R.SILENCE = launch, 900
    maps = a.maps
    REGION[:] = [f'test_region {a.region}'] if a.region else []
    if a.what == 'make':
        with ThreadPoolExecutor(2) as pool:         # each takes three threads
            return 0 if all(pool.map(lambda n: make(M.Map(n)), maps or BIG)) else 1
    if a.what == 'way':
        lines, until, maps = ['nav_tell 1', 'host_framerate 0.05', f'nav_use {0 if a.nodes else 1}', f'vis_wait nav_wait test_way {maps[0]}'], ('TEST ways: done',), maps[1:]
    elif a.what == 'hunter':
        lines, until, maps = ['mp_allowmonsters 1', 'nav_tell 1', 'host_framerate 0.05', f'vis_wait nav_wait test_hunt_one {0 if a.nodes else 1} {maps[0]}'], ('TEST hunt: done',), maps[1:]
    elif a.what == 'slopes':
        lines, until = [f'vis_wait test_slopes {a.places} {a.seed}'], ('TEST slopes: done',)
    elif a.what == 'ways':       # twenty frames a second of the game, as fast as it goes
        lines, until = ['sys_ticrate 1000', 'host_framerate 0.05', f'vis_wait test_ways {a.pairs} {a.seed} 60 {a.distance}'], ('TEST ways: done',)
    elif a.what == 'hunt':
        lines, until = ['mp_allowmonsters 1', 'sys_ticrate 1000', 'host_framerate 0.05', f'vis_wait test_hunt {a.pairs} {a.seed} {a.distance} {a.kind}'], ('TEST hunt: done',)
    else:
        lines, until, maps = [f'vis_wait {c}' for c in (maps[0] + ';test_state done').split(';')], (a.until,), maps[1:]
    with ThreadPoolExecutor(5) as pool:
        for name, (end, text) in zip(maps or BIG, pool.map(lambda n: ask(n, lines, until, a.timeout), maps or BIG)):
            print(name, end)
            for l in dict.fromkeys(l for l in text.splitlines() if l.startswith(('TEST', 'nav')) and not l.startswith('TEST done ')):
                print('  ', l)


if __name__ == '__main__':
    sys.exit(main())
