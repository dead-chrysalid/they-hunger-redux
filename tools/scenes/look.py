"""Pictures of a scene, to look at it critically, and how long its frames take.

    python look.py SCENE_FOLDER NAME [place ...]        pictures: work/maps/<scene folder>/NAME.png, one file each in NAME/
    python look.py SCENE_FOLDER NAME --speed [place ...] milliseconds of processor and graphics card for each place, at 3440x1440

A place is        seat:S[,yaw,pitch]                   from the driver's seat, the car standing S units along its way
                  road:S,LAT,UP,yaw,pitch              beside the road: S and LAT as in ride.py, yaw 0 looks along the road
                  at:x,y,z,yaw,pitch                   anywhere
                  play:SECONDS[,yaw,pitch]             the scene by itself, from the start or from the last place
Between places: lua:part("car","lamps",0)   raw:script_restart (a console command)
The window is hidden, its folder is work/regress/<scene folder>-look. The game is the build of this worktree, or the live one.
--map=NAME: another map of the scene, with `at` and `play` only. --bright: the pictures brighter than in the game. --torch: with the flashlight, for details. --second: at the same time as another one
"""
import json
import re
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
import mega as M                # noqa: E402
import regress as R             # noqa: E402
import stage                    # noqa: E402

READY = 'stop("start") stop("rain") fade_in(0.1) part("car","lamps",1) part("car","gauges",1) anim("car","drive") seat("car",EYE,{side=179,up=80,down=80})'


def look(scene, name, places, speed=False, bright=False, size=(1280, 536), torch=False, second=False, world='ride'):
    box = stage.stage(M.RUNTIME, R.SANDBOX / f'{scene.name}-look{2 if second else 1}', scene, HERE.parents[1])
    out = R.ROOT / 'work/maps' / scene.name / name
    out.mkdir(parents=True, exist_ok=True)
    keep = [l.strip() for l in (M.RUNTIME / 'HungerRedux/rt.cfg').read_text(errors='replace').splitlines()
            if l.startswith('rt_') and not l.startswith(('rt_lightmap_bake', 'rt_weather_zone', 'rt_vsync'))]
    (out / 'speed.csv').unlink(missing_ok=True)
    lines = [*R.SETUP, *keep, 'rt_lightmap_samples 64', 'volume 0', 'MP3Volume 0', 'hud_draw 0', f'map {world}', f'@waitmap {world}', 'con_notifytime 0', 'notarget', 'god', '@wait 120']
    if speed:
        lines[lines.index('host_framerate 0.02')] = 'host_framerate 0'
        lines += ['r_cpu_profile 1']
    import ride
    files, titles, seated = [], [], False
    for i, p in enumerate(places):
        kind, _, rest = p.partition(':')
        if kind in ('lua', 'raw'):
            lines += [f'script_run {rest}' if kind == 'lua' else rest, '@wait 2']
            continue
        v = [float(x) for x in rest.split(',')]
        if kind == 'seat':
            if not seated:
                lines += [f'script_run {READY}', '@wait 20']
            seated = True
            lines += [f'script_run drive("car","road",0,0,{v[0]:g})', '@wait 6', f'test_look {v[2] if len(v) > 2 else 0:g} {v[1] if len(v) > 1 else 0:g}']
        elif kind == 'play':
            lines += [f'@wait {round(v[0] * 50)}', *([f'test_look {v[2]:g} {v[1]:g}'] if len(v) > 2 else [])]
        else:
            if kind == 'road':
                s, lat, up, yaw, pitch = v
                q = ride.place(s, lat, up, 'ground')
                v = [*map(float, q), yaw + float(np.degrees(ride.heading(s))), pitch]
            if seated or not files:
                lines += [*([f'script_run {READY}', '@wait 4', 'script_run seat()', '@wait 4'] if world == 'ride' else []), 'noclip', 'r_drawviewmodel 0', *(['give item_suit', '@wait 5', 'impulse 100'] if torch else [])]
                torch = False
            seated = False
            lines += [f'test_place {v[0]:.0f} {v[1]:.0f} {v[2] - 28:.0f} {v[3]:.1f} {v[4]:.1f}']
        f = out / f'{i:02}.png'
        f.unlink(missing_ok=True)
        files.append(f)
        titles.append(p)
        lines += ['@wait 45', *([f'rt_bench_begin p{i}', '@wait 300', f'rt_bench_end "{(out / "speed.csv").as_posix()}" "x"'] if speed else []), f'rt_bench_capture "{f.as_posix()}"', '@wait 5']
    (box / 'script.txt').write_text('\n'.join([*lines, '@wait 5', 'quit']) + '\n')
    (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
    w, h = (3440, 1440) if speed else size
    text, end = R.launch(box, ['-windowed', '-width', str(w), '-height', str(h), '-dev', '1', '-log', '+exec', 'regress.cfg'], 170)
    text = re.sub(r'\^\d', '', text)
    (out / 'log.txt').write_text(text, encoding='utf-8')
    print(end, *sorted({l[:200] for l in text.splitlines() if re.search(r'script.*(error|mistake)|Host_Error|Sys_Error|can.t find|ride\.lua|script\.lua|go_map', l, re.I)})[:12], sep='\n  ')
    if speed:
        import csv
        for r in csv.DictReader(open(out / 'speed.csv')):
            print('  ' + '  '.join(f'{k} {v}' for k, v in r.items() if k in ('name', 'spot', 'frames') or k.endswith('avg_ms') and float(v or 0) > .15))
    from PIL import Image, ImageDraw
    cols = 2
    tw, th = 900, round(900 * h / w)
    sheet = Image.new('RGB', (cols * tw, (len(files) + cols - 1) // cols * th))
    pen = ImageDraw.Draw(sheet)
    curve = [min(255, int((v / 255) ** (.6 if bright else 1) * 255)) for v in range(256)] * 3
    for i, (f, t) in enumerate(zip(files, titles)):
        x, y = i % cols * tw, i // cols * th
        if f.exists():
            im = Image.open(f).convert('RGB')
            g = np.asarray(im.convert('L'))
            t += f'   mean {g.mean():.0f}, half below {np.percentile(g, 50):.0f}, brightest tenth over {np.percentile(g, 90):.0f}'
            sheet.paste(im.resize((tw, th)).point(curve), (x, y))
        pen.text((x + 4, y + 4), t, fill='yellow')
    sheet.save(out.with_suffix('.png'))
    print(out.with_suffix('.png'))
    return text


if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    look(Path(a[0]).resolve(), a[1], a[2:], '--speed' in sys.argv, '--bright' in sys.argv, torch='--torch' in sys.argv, second='--second' in sys.argv,
         world=next((x[6:] for x in sys.argv if x.startswith('--map=')), 'ride'))
