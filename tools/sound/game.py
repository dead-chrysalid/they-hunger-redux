"""Runs the game out of sight and without a loudspeaker, and keeps what it mixed. For tests/tools in this folder.

    from game import play
    text, sounds = play('they22', ['s_record a', 's_play_near ambience/x.wav 0 100 0', '@seconds 2', 's_record'])
    sounds['a']         [2, samples], 1 is the loudest there is
"""
import os
import re
import sys
import wave
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
os.environ.setdefault('MEGA_VIS', str(HERE.parents[2] / 'vis-merge'))
import mega as M                # noqa: E402
import regress as R             # noqa: E402

QUIET = ['volume 1', 'MP3Volume 1', 'host_framerate 0', 'fps_max 144', 's_mixer 1', 's_headphones 1', 's_room 1', 's_smooth 0', 'con_notifytime 0']


def own_box(name):
    """a game folder for the original maps, with the programs of this worktree"""
    with M.LINKS:               # mega.py changes the list of folders for a moment
        R.with_extra = True
        box = R.sandbox(f'sound-{name}', M.RUNTIME, R.binaries(M.RUNTIME, True))
    for part in ('HungerRedux/maps', 'HungerRedux/scripts', 'rt/scenes'):        # the ride is not in the live game yet
        for f in (R.EXTRA / part).rglob('*'):
            if f.is_file():
                target = box / part / f.relative_to(R.EXTRA / part)
                target.parent.mkdir(parents=True, exist_ok=True)
                R.refresh(f, target)
    return box


def play(where, lines, box='test', timeout=100, script=None, size=(640, 360)):
    os.environ['SDL_AUDIODRIVER'] = 'dummy'             # a device that nobody hears
    big = M.R.ROOT / f'work/maps/{where}/world.glb'
    lines = [*QUIET, *lines]
    if big.exists():
        m = M.Map(where)
        folder = R.SANDBOX / f'{where}-sound{box}'
        forget(folder)
        text, end = M.run(m, f'sound{box}', lines, (640, 360), timeout)
    else:
        folder = own_box(box)
        if script:
            (folder / f'HungerRedux/maps/{where}').mkdir(exist_ok=True)
            (folder / f'HungerRedux/maps/{where}/script.lua').write_text(script)
        forget(folder)
        text, end = play_lines(folder, size, [f'map {where}', f'@waitmap {where}', 'notarget', 'god', '@wait 40', *lines], timeout)
    if end != 'ok':
        print(f'{where}: {end}')
    return text, {f.stem: read(f) for f in (folder / 'HungerRedux').glob('*.wav')}


def play_lines(box, size, lines, timeout):
    """R.play_lines with a window of another size"""
    (box / 'script.txt').write_text('\n'.join([*R.SETUP, *lines, 'quit']) + '\n')
    (box / 'HungerRedux/regress.cfg').write_text(f'rt_bench_run "{(box / "script.txt").as_posix()}"\n')
    text, end = R.launch(box, ['-windowed', '-width', str(size[0]), '-height', str(size[1]), '-dev', '1', '-log', '+exec', 'regress.cfg'], timeout)
    return re.sub(r'\^\d', '', text), end


def forget(folder):
    for f in (folder / 'HungerRedux').glob('*.wav'):
        f.unlink()


def read(file):
    with wave.open(str(file), 'rb') as w:
        return np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, 2).T / 32768


def said(text, sign):
    return [re.sub(r'^\[[^\]]*\] ?', '', l) for l in text.splitlines() if sign in l]
