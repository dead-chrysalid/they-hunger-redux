"""The game folder to try fire in, and short tests in it.

    python tools/fire/try.py play                    work/fire-try: the test map with the player's settings
    python tools/fire/try.py test LABEL FILE [W H] [--config]
                                                     runs the console lines of FILE, returns its console output

Both use the programs built in this worktree, the live game as links, and the files of the content repository that the
live game does not have yet. Nothing in the live game is changed.
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
CODE = HERE.parents[1]
os.environ.setdefault('MEGA_CODE', str(CODE))
sys.path[:0] = [str(HERE.parent), str(HERE.parent / 'scenes')]
import regress as R     # noqa: E402
import stage            # noqa: E402

CONTENT = R.ROOT / 'repos/content'
LIVE = R.ROOT / 'work/editor'
SCENE = R.ROOT / 'work/maps/firetest/scene'
BLENDER = r'D:\Modding\theyhunger\Blender 5.2.2\blender.exe'
FILES = ['models/weapons/view/v_molotov.mdl', 'models/weapons/world/w_molotov.mdl', 'gfx/inventory/molotov.png', 'gfx/inventory/molotov_spin.png',
         'sprites/hud.json', 'sprites/HUD/weapons/molotov.png', 'sprites/fx/scorch.png', 'sprites/fx/fuel.png', *(f'sound/fire/{p.name}' for p in sorted((CONTENT / 'HungerRedux/sound/fire').glob('*.wav')))]


def scene():
    glb = SCENE / 'HungerRedux/maps/firetest/world.glb'
    if not glb.exists() or glb.stat().st_mtime < (HERE / 'room.py').stat().st_mtime:
        out = subprocess.run([BLENDER, '-b', '--factory-startup', '-P', str(HERE / 'room.py'), '--', str(glb)], capture_output=True, text=True)
        if not glb.exists() or 'Traceback' in out.stdout + out.stderr:
            sys.exit(out.stdout[-3000:] + out.stderr[-3000:])
    for f in FILES:
        R.refresh(CONTENT / 'HungerRedux' / f, SCENE / 'HungerRedux' / f)
    shutil.copy2(HERE / 'firetest.lua', SCENE / 'HungerRedux/maps/firetest/script.lua')
    (SCENE / 'rt/data').mkdir(parents=True, exist_ok=True)
    (SCENE / 'rt/data/weather.json').write_text('{"maps": {"firetest": {"weather": "cloudy night", "adjust": {}}}}')
    return SCENE


def build(name, config):
    box = stage.stage(LIVE, name, scene(), CODE, config)
    R.refresh(CONTENT / 'HungerRedux/fire_materials.txt', box / 'HungerRedux/fire_materials.txt')
    return box


def play():
    box = R.ROOT / 'work/fire-try'
    program = box / 'rt_bin/xash3d.exe'
    try:
        if program.exists():
            open(program, 'r+b').close()
    except OSError:
        sys.exit('work/fire-try: somebody plays there right now. Nothing changed')
    # the settings somebody changed in this folder stay
    own = {f: f.read_bytes() for f in (box / 'HungerRedux').glob('*.cfg')} if box.exists() else {}
    build(box, True)
    for f, content in own.items():
        f.write_bytes(content)
    (box / 'StartGame.cmd').write_text('@echo off\nrem The fire test map in a game folder of its own.\ncd /d "%~dp0"\n"rt_bin\\xash3d.exe" -game HungerRedux -console -developer 1 +map firetest %*\n')
    print(box / 'StartGame.cmd')


def test(label, lines, width=960, height=540, timeout=150, config=False):
    box = build(R.SANDBOX / f'fire-{label}', config)
    (box / 'script.txt').write_text('\n'.join([*R.SETUP, 'cl_inv_showcase 0', *lines, 'quit']) + '\n')
    (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
    text, end = R.launch(box, ['-windowed', '-width', str(width), '-height', str(height), '-dev', '1', '-log', '+exec', 'regress.cfg'], timeout)
    return re.sub(r'\^\d', '', text), end, box


if __name__ == '__main__':
    if sys.argv[1] == 'play':
        play()
    else:
        size = [int(x) for x in sys.argv[4:6] if x.isdigit()]
        text, end, box = test(sys.argv[2], Path(sys.argv[3]).read_text().splitlines(), *size, config='--config' in sys.argv)
        print(end, box)
        print('\n'.join(l for l in text.splitlines() if re.search(r'^(TEST|fire|FIRE|script)|error|cannot|could not|missing|Benchmark|vulkan|validation', l, re.I))[-6000:])
