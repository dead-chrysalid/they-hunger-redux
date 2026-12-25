"""How fast is a big map with the player's own settings (3440x1440), and where do hitches come from?

    python tools/profile/play.py episode1 --label before --reports --places x,y,z,yaw[,pitch] ...
    python tools/profile/play.py episode1 --label before --route 1000 [--seconds 90]       along all node points of the map
    python tools/profile/play.py episode1 --label before --save FOLDER/game.sav                the saved game of a bug report, as it was
    ... --again                                                          places, route, the same places again

Uses the build of this worktree (MEGA_CODE) and the map with its light from work/maps. Holds all places for windows with graphics, so that
no other test draws meanwhile. What it finds lands in work/maps/<map>/speed/<label>: a table of single frames, pictures, the output.
Times: "frame" is what one sees; "cpu" is the frame without waiting for the graphics card; "gpu" is what the card needs.
"""
import argparse
import contextlib
import csv
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import mega as M                # noqa: E402
import regress as R             # noqa: E402
import profile                  # noqa: E402  (the one in this folder)

NOT = re.compile(r'rt_(lightmap_bake|weather_zone|vsync|framegen|bench)')
PARTS = ('other', 'server', 'send', 'client', 'wait', 'draw', 'hud', 'submit', 'sound')


def reports(name):
    found = []
    for f in sorted((R.ROOT / 'work/whole-try/HungerRedux/reports').glob(f'{name}_*/report.txt')):
        t = f.read_text(errors='replace')
        eye = [float(v) for v in re.search(r'^camera (.*)', t, re.M)[1].split()]
        at = [float(v) for v in re.search(r'^player (.*)', t, re.M)[1].split()]
        found.append((f.parent.name, [*at, eye[4], eye[3]], float(re.search(r'([\d.]+) frames per', t)[1])))
    return found


@contextlib.contextmanager
def all_windows(count=R.PLAY_WORKERS):
    """All places for windows with graphics"""
    with R.window() if count else contextlib.nullcontext():
        if count > 1:
            with all_windows(count - 1):
                yield
        else:
            yield


def play(m, lines, label, size=(3440, 1440), timeout=400, settings=(), saved=None, alone=True):
    """Runs console lines in the map with all settings of the player. Real time, not the fixed steps of the other tests"""
    M.KEYS = re.compile(r'(?!%s)(rt|r|gl|fps)_\w+ ' % NOT.pattern)
    setup, launch = R.SETUP, R.launch
    R.SETUP = [l for l in setup if not l.startswith('host_framerate')] + [*settings]

    def started(box, *a, **k):  # the places are ours already
        if saved:
            folder = box / 'HungerRedux/save'
            assert not R.is_link(folder)
            folder.mkdir(exist_ok=True)
            shutil.copy2(saved, folder / 'measured.sav')
        return R.started_in(box, *a, **k)
    R.launch = started
    R.SILENCE = 150
    try:
        with R.window(1, 'measure') if alone else contextlib.nullcontext(), all_windows() if alone else R.window():      # one after another, or two of them hold some places each and wait forever
            return M.run(m, f'speed-{label}', ['rt_lightmap_samples 512', 'hud_draw 1', *lines], size, timeout)
    finally:
        R.SETUP, R.launch = setup, launch


def sample(box, seconds, out, began):
    exe = profile.sampler(R.SANDBOX)
    log = box / 'output.txt'
    while not log.exists() or log.stat().st_mtime < began or 'SAMPLE_NOW' not in log.read_text(errors='replace'):
        time.sleep(0.2)
    find = f"(Get-CimInstance Win32_Process | Where-Object {{ $_.ExecutablePath -eq '{box / 'rt_bin/xash3d.exe'}' }}).ProcessId"
    pid = subprocess.run(['powershell', '-NoProfile', '-Command', find], capture_output=True, text=True).stdout.split()
    if pid:
        code = Path(os.environ['MEGA_CODE'])
        subprocess.run([exe, pid[0], str(seconds), ';'.join(str(code / s) for s in (*profile.SYMBOLS, 'rtgl1/Build/x64-Release/Release')), str(out)])


def table(file):
    rows = list(csv.reader(open(file, encoding='utf-8', errors='replace')))
    head, rows = rows[0], [r for r in rows[1:] if len(r) >= 14]
    return {h: np.array([float(r[i]) for r in rows]) for i, h in enumerate(head[:12])}, [r[12] for r in rows], [','.join(r[13:]) for r in rows]


def line(t, some=slice(None)):
    f = np.sort(t['frame'][some])
    cpu = t['frame'][some] - t['wait'][some]
    return (f'{1000 / f.mean():4.0f} fps, worst 1% {f[-max(len(f) // 100, 1):].mean():5.1f} ms | cpu {np.median(cpu):5.2f}: '
            + ' '.join(f'{p} {np.median(t[p][some]):.2f}' for p in PARTS if p != 'wait' and np.median(t[p][some]) >= 0.05))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('map')
    ap.add_argument('--label', default='now')
    ap.add_argument('--reports', action='store_true', help='the places of the player\'s bug reports')
    ap.add_argument('--places', nargs='*', default=[])
    ap.add_argument('--route', type=float, help='speed in units a second')
    ap.add_argument('--seconds', type=float, default=40)
    ap.add_argument('--again', action='store_true', help='the places before and after the route: what does the time that one has played cost?')
    ap.add_argument('--saves', type=int, default=0, help='saved games on the way, as the game does it')
    ap.add_argument('--start', help='x,y,z: where the route begins')
    ap.add_argument('--save', help='a saved game to load first. Its place is measured as "saved"')
    ap.add_argument('--then', action='append', default=[], help='a console line, and the last place is measured again')
    ap.add_argument('--console', action='append', default=[])
    ap.add_argument('--frames', type=int, default=300)
    ap.add_argument('--functions', type=float, default=0, help='sample the main thread for that many seconds, at the last place or on the route')
    ap.add_argument('--size', default='3440x1440')
    ap.add_argument('--shared', action='store_true', help='next to the tests of others: for counts (r_pieces), the times mean nothing')
    a = ap.parse_args([' ' + x if re.match(r'-[\d.]', x) else x for x in sys.argv[1:]])
    m = M.Map(a.map)
    out, began = m.out / 'speed' / a.label, time.time()
    out.mkdir(parents=True, exist_ok=True)
    places = [(p.strip(), [float(v) for v in p.split(',')], 0) for p in a.places] + (reports(a.map) if a.reports else [])
    places += [(x, x, 0) for x in a.then]
    lines = ['load measured', '@wait 30', f'@waitmap {m.name}', '@seconds 3'] if a.save else []
    lines += ['god', '@wait 200', *a.console]
    if a.save:
        places.insert(0, ('saved', None, 0))

    def measure(table):
        for f in (out / f'{table}-gpu.csv',):
            f.unlink(missing_ok=True)
        yield f'frame_log "{(out / f"{table}.csv").as_posix()}"'
        for i, (_, p, _) in enumerate(places):
            if isinstance(p, str):
                yield p
            elif p:
                x, y, z, yaw, pitch = [*p, 0, 0][:5]
                yield f'test_place {x:g} {y:g} {z:g} {yaw:g} {pitch:g}'
            yield from ('@wait 200', f'frame_log mark place{i}', f'rt_bench_begin p{i}', f'@wait {a.frames}',
                        f'rt_bench_end "{(out / f"{table}-gpu.csv").as_posix()}" x', 'frame_log mark moving', f'rt_bench_capture "{(out / f"{table}{i}.png").as_posix()}"', '@wait 4')
        yield 'frame_log off'
    if places:
        lines += measure('places')
    if a.functions and not a.route:
        lines += ['echo SAMPLE_NOW', f'@seconds {a.functions + 1}']
    if a.route:
        if a.start:
            lines += ['test_place ' + a.start.strip().replace(',', ' '), '@wait 100']
        lines += [f'frame_log "{(out / "route.csv").as_posix()}"', f'test_route {a.route:g} {a.seconds:g}', *(['echo SAMPLE_NOW'] if a.functions else []),
                  *(x for _ in range(a.saves) for x in (f'@seconds {a.seconds / (a.saves + 1):.1f}', 'autosave')), f'@seconds {a.seconds / (a.saves + 1):.1f}', 'frame_log off']
        if a.again:
            lines += measure('again')
    size = tuple(int(v) for v in a.size.split('x'))
    if a.functions:
        threading.Thread(target=sample, args=(R.SANDBOX / f'{m.name}-speed-{a.label}', a.functions, out / 'functions.txt', time.time()), daemon=True).start()
    text, end = play(m, lines, a.label, size, 500, saved=a.save, alone=not a.shared)
    (out / 'output.txt').write_text(text, encoding='utf-8')
    print(end)
    show(m, a.label, places, began)


def show(m, label, places=(), began=0):
    out = m.out / 'speed' / label
    for table_ in ('places', 'again'):
        if not places or not (out / f'{table_}.csv').exists() or (out / f'{table_}.csv').stat().st_mtime < began:
            continue
        print(table_)
        t, slow, notes = table(out / f'{table_}.csv')
        gpu = {r['label']: float(r['gpu_avg_ms']) for r in csv.DictReader(open(out / f'{table_}-gpu.csv'))}
        begins = {int(n[1]): i for i, x in enumerate(notes) for n in [re.search(r'MARK place(\d+)', x)] if n}
        ends = [i for i, x in enumerate(notes) if 'MARK moving' in x]
        for i, (name, _, was) in enumerate(places):
            if i in begins:
                stop = next((e for e in ends if e > begins[i]), len(notes))
                print(f'{name[:34]:34} {f"({was:.0f})" if was else ""} gpu {gpu.get(f"p{i}", 0):5.2f} | {line(t, slice(begins[i], stop))}')
    if (out / 'route.csv').exists() and (out / 'route.csv').stat().st_mtime > began:
        t, slow, notes = table(out / 'route.csv')
        print('route', line(t), f'| {len(slow)} frames, {(t["frame"] > 30).sum()} over 30 ms, {(t["frame"] > 14).sum()} over 14 ms')
        cpu = t['frame'] - t['wait']
        print('  cpu over 7 ms:', f'{100 * (cpu > 6.94).mean():.0f}% of the frames')
        for i in np.argsort(-t['frame'])[:14]:
            print(f'  {t["time"][i]:7.1f} s {t["frame"][i]:6.1f} ms:', ' '.join(f'{p} {t[p][i]:.1f}' for p in PARTS if t[p][i] >= 1), '|', slow[i][:80], '|', notes[i][:160])


if __name__ == '__main__':
    main()
