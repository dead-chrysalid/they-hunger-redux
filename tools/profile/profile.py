"""Where does the time of a frame go? Plays a map in a window of its own, at several places, and says it.

python tools/profile/profile.py church -1000,-1850,100,200 -596,-2650,100,270 [--built] [--functions] [--seconds 12]

A place is x,y,z,yaw. For each: frames per second, milliseconds on the graphics card and in the drawing code.
--functions also samples the main thread and lists the functions it was in. Needs Visual Studio to build sampler.cpp once.
Uses the settings of the game (rt.cfg) at 3440x1440. Pictures and tables land in work/regress/profile-<map>.
"""
import argparse
import csv
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import regress as R

SYMBOLS = ('engine/engine/x64/Release', 'engine/ref/gl/x64/Release', 'sdk/build/dlls/Release', 'sdk/build/cl_dll/Release')
VCVARS = Path('C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat')


def sampler(folder):
    exe = folder / 'sampler.exe'
    if not exe.exists() or exe.stat().st_mtime < (HERE / 'sampler.cpp').stat().st_mtime:
        build = folder / 'build.cmd'
        build.write_text(f'@call "{VCVARS}" >nul\n@cl /nologo /O2 /EHsc /std:c++17 /Fo"{folder}\\\\" /Fe:"{exe}" "{HERE / "sampler.cpp"}" dbghelp.lib winmm.lib psapi.lib\n')
        done = subprocess.run(['cmd', '/c', str(build)], capture_output=True, text=True)
        if not exe.exists():
            sys.exit('could not build the sampler:\n' + done.stdout[-800:])
    return exe


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('map')
    ap.add_argument('places', nargs='+')
    ap.add_argument('--built', action='store_true', help='the last build instead of the deployed one')
    ap.add_argument('--functions', action='store_true')
    ap.add_argument('--seconds', type=float, default=12)
    ap.add_argument('--settle', type=int, default=600, help='frames before the first place')
    ap.add_argument('--console', action='append', default=[], help='a line for the console, before the first place')
    # places can begin with a minus sign
    args = ap.parse_args([' ' + a if re.match(r'-[\d.]', a) else a for a in sys.argv[1:]])

    runtime = R.ROOT / R.STATE['runtime']
    box = R.sandbox(f'profile-{args.map}', runtime, R.binaries(runtime, args.built))
    here = box / 'HungerRedux/maps' / args.map
    source = runtime / 'HungerRedux/maps' / args.map
    if (source / 'world.glb').exists():
        here.mkdir(exist_ok=True)
        for f in ('world.glb', 'world.vis', 'script.lua'):
            if (source / f).exists():
                shutil.copy(source / f, here / f)
        light = runtime / 'rt/scenes' / args.map
        if light.exists():
            shutil.copytree(light, box / 'rt/scenes' / args.map, dirs_exist_ok=True)
    table, out = box / 'times.csv', box / 'output.txt'
    for f in (table, out):
        f.unlink(missing_ok=True)

    settings = [l.strip() for l in open(runtime / 'HungerRedux/rt.cfg', errors='replace')
                if re.match(r'rt_\w+ ', l) and not re.match(r'rt_(lightmap_bake|weather_zone|vsync|framegen|bench)', l)]
    lines = [*settings, 'rt_vsync 0', 'fps_max 1000', f'map {args.map}', f'@waitmap {args.map}', f'@wait {args.settle}', 'god',
             'notarget', 'r_cpu_profile 1', *args.console]
    for i, place in enumerate(args.places):
        lines += [f'test_place {" ".join(place.strip().split(","))}', '@wait 150', f'echo PLACE_{i}', f'rt_bench_begin p{i}', '@wait 400',
                  f'rt_bench_end "{table.as_posix()}" x', f'rt_bench_capture "{(box / f"place{i}.png").as_posix()}"', '@wait 3']
    lines.append('echo PLACE_end')

    def sample():
        while not out.exists() or 'PLACE_0' not in out.read_text(errors='replace'):
            time.sleep(0.1)
        find = f"(Get-CimInstance Win32_Process | Where-Object {{ $_.ExecutablePath -eq '{box / 'rt_bin/xash3d.exe'}' }}).ProcessId"
        pid = subprocess.run(['powershell', '-NoProfile', '-Command', find], capture_output=True, text=True).stdout.split()
        if pid:
            subprocess.run([sampler(box), pid[0], str(args.seconds), ';'.join(str(HERE.parents[1] / s) for s in SYMBOLS), str(box / 'functions.txt')])

    if args.functions:
        sampler(box)
        threading.Thread(target=sample, daemon=True).start()
    launch = R.launch
    R.launch = lambda b, a, t: launch(b, [{'640': '3440', '360': '1440'}.get(v, v) for v in a], t)
    text, end = R.play_lines(box, lines, 60 + 10 * len(args.places))
    if end != 'ok' or not table.exists():
        sys.exit(f'{end}: see {out}')
    for i, row in enumerate(csv.DictReader(open(table))):
        frames = sorted(float(r['cpu_ms']) for r in csv.DictReader(open(box / f'p{i}.frames.csv')))
        slow = frames[-max(len(frames) // 100, 1):]
        part = text.split(f'PLACE_{i}\n')[-1].split('PLACE_')[0]
        cpu = {k: [float(v) for v in re.findall(rf'^ +{k} +([\d.]+) /', part, re.M)] for k in ('renderer', 'studio models')}
        cpu = {k: sum(v) / len(v) if v else 0 for k, v in cpu.items()}
        count = re.findall(r'studio models +(\d+) per', part)
        print(f'{args.places[i].strip():24} {1000 * len(frames) / sum(frames):4.0f} fps, slowest 1% {1000 * len(slow) / sum(slow):4.0f} | '
              f'graphics card {float(row["gpu_avg_ms"]):5.2f} ms: lamps {float(row["direct_ms"]):4.2f}, objects {float(row["scene_ms"]):4.2f}, '
              f'upscaler {float(row["upscale_avg_ms"]):4.2f}, effects {float(row["post_avg_ms"]):4.2f} | '
              f'drawing code {cpu["renderer"]:5.2f} ms | {float(row["lights"]):3.0f} lamps, {count[-1] if count else "?"} models')
    if args.functions and (box / 'functions.txt').exists():
        print((box / 'functions.txt').read_text())
    print(f'pictures and tables: {box}')


if __name__ == '__main__':
    main()
