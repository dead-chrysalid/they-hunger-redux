"""Is something hidden that can be seen? Without graphics, some seconds for each map.

    python tools/vis_check.py [--places 400] [--seed 1] [map ...]       without a name: all big maps
    python tools/vis_check.py --bake [map ...]                          works out world.vis again, into the folder MEGA_VIS (else work/speed-vis)
    python tools/vis_check.py --learn 40000 [map ...]                   only looks from so many more places and adds what was missing there

From random places where a player can stand, lines go to points on every object of the map. What they reach has to be sent to the client
(engine/engine/server/sv_vischeck.c). Details of what is missing: work/maps/<map>/vis_check.txt.
"""
import argparse
import os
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
KEPT = Path(os.environ.get('MEGA_VIS') or R.ROOT / 'work/speed-vis')
local = threading.local()
graphics = R.launch


def launch(box, args, timeout, graphics_=True, until=()):
    """In place of the window that mega.py would open: the server alone"""
    lines = getattr(local, 'lines', None)
    if lines is None:
        return graphics(box, args, timeout, graphics_, until)
    if getattr(local, 'bake', False):
        (box / 'HungerRedux/maps' / local.map / 'world.vis').unlink(missing_ok=True)
    (box / 'HungerRedux/regress.cfg').write_text('sv_cheats 1\nsys_ticrate 100\n' + '\n'.join(lines) + '\n')
    return R.started_in(box, ['-dedicated', '-dev', '1', '+maxplayers', '1', '+mp_allowmonsters', '1', '+map', local.map, '+exec', 'regress.cfg'], timeout, until)


def check(name, places, seed, bake=False, learn=0, why=()):
    m = M.Map(name)
    out = m.out / 'vis_check.txt'
    box = R.SANDBOX / f'{name}-vis'
    own = os.environ.pop('MEGA_VIS', None) if bake else None       # what is there would be loaded
    if bake:
        (box / f'HungerRedux/maps/{name}/world.vis').unlink(missing_ok=True)
        local.bake = True
    local.map, local.lines = name, [f'vis_wait vis_check {places} "{out.as_posix()}" {seed}']
    local.lines[:0] = ['vis_wait vis_why ' + w.replace(',', ' ') for w in why]
    if learn:
        local.lines.insert(0, f'vis_wait vis_learn {learn} {seed + 1}')
    text, end = M.run(m, 'vis', [], timeout=900, until=('vis_check:',))
    found = list(dict.fromkeys(re.findall(r'(?:vis_check:|vis_learn:|LOST:|MOST:|BLIND:|world\.vis:|vis_why:|eyes at|own cube|next cube) .*', text)))
    local.bake = False
    if bake or learn:
        if end == 'ok':
            KEPT.mkdir(exist_ok=True)
            shutil.copy2(box / f'HungerRedux/maps/{name}/world.vis', KEPT / f'{name}.vis')
        if own:
            os.environ['MEGA_VIS'] = own
    return name, end, found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('maps', nargs='*')
    ap.add_argument('--places', type=int, default=400)
    ap.add_argument('--seed', type=int, default=4711)
    ap.add_argument('--bake', action='store_true')
    ap.add_argument('--learn', type=int, help='places to learn from (with --bake: 40000)')
    ap.add_argument('--why', action='append', default=[], help='x,y,z: which objects are sent to eyes there, and why (up to three)')
    ap.add_argument('--at-once', type=int, default=3)
    a = ap.parse_args()
    R.launch, R.SILENCE = launch, 900
    good, learn = True, a.learn if a.learn is not None else 40000 if a.bake else 0
    with ThreadPoolExecutor(1 if a.bake or learn else a.at_once) as pool:
        for name, end, found in pool.map(lambda n: check(n, a.places, a.seed, a.bake, learn, a.why), a.maps or BIG):
            print(name, end, *found, sep='\n  ', flush=True)
            good &= end == 'ok' and any(re.search(r': [1-9]\d* places, [1-9].* 0 missing', f) for f in found)
    print('ALL GOOD' if good else 'SOMETHING IS MISSING')
    return 0 if good else 1


if __name__ == '__main__':
    sys.exit(main())
