"""A game folder of its own for a scene: everything of the real game as links, plus the files of the scene.

    python stage.py RUNTIME BOX SCENE_FOLDER [--config]

SCENE_FOLDER has the same layout as a game folder: HungerRedux/{models,maps,sound,...}, rt/scenes/... and
rt/data/*.json with what has to be added to the game's own lists (textures.json, weather.json). Nothing in the real
game is changed. --config: with the player's own settings, to be played instead of tested.
"""
import json
import os
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import regress as R             # noqa: E402


def programs(runtime, code):
    found = R.binaries(runtime, False)
    for name, path in {'rt_bin/RayTracedGL1.dll': 'rtgl1/Build/x64-Release/Release/RayTracedGL1.dll', 'rt_bin/ref_gl.dll': 'engine/ref/gl/x64/Release/ref_gl.dll',
                       'rt_bin/menu.dll': 'mainui/x64/Release/menu.dll', 'rt_bin/xash.dll': 'engine/engine/x64/Release/xash.dll',
                       'HungerRedux/dlls/einar_amd64.dll': 'sdk/build/dlls/Release/einar_amd64.dll',
                       'HungerRedux/cl_dlls/client_amd64.dll': 'sdk/build/cl_dll/Release/client_amd64.dll', 'rt/shaders': 'rtgl1/Build/x64-Release/shaders'}.items():
        if (code / path).exists():
            found[name] = code / path
    return found


def overlay(live, own, box):
    """box = everything in live, as links or copies, with the files of `own` on top"""
    if R.is_link(box):
        os.rmdir(box)
    box.mkdir(parents=True, exist_ok=True)
    names = {p.name for p in live.iterdir()} if live.exists() else set()
    for f in (live.iterdir() if live.exists() else ()):
        if f.is_dir():
            if (own / f.name).is_dir():
                overlay(f, own / f.name, box / f.name)
            else:
                R.link(f, box / f.name)
        elif not (own / f.name).exists():
            R.refresh(f, box / f.name)
    for f in own.iterdir():
        if f.is_dir() and f.name not in names:
            overlay(live / f.name, f, box / f.name)
        elif f.is_file():
            R.refresh(f, box / f.name)


def merged(name, live, own):
    if name == 'textures.json':
        mine = {e['textureName'].lower() for e in own['array']}
        live['array'] = [e for e in live['array'] if e['textureName'].lower() not in mine] + own['array']
    else:
        for k, v in own.items():
            live[k] = {**live[k], **v} if isinstance(v, dict) and isinstance(live.get(k), dict) else v
    return live


def stage(runtime, box, scene, code, config=False):
    keep, data, aside = (R.SANDBOX, R.LINKED), box / 'rt/data', box / 'rt/data.own'
    # folders that are a mixture must not become links again
    R.SANDBOX, R.LINKED = box.parent, [d for d in R.LINKED if not (scene / 'HungerRedux' / d).is_dir()]
    if data.exists() and not R.is_link(data):
        data.rename(aside)
    try:
        found = programs(runtime, code)
        # to be played: shaders of its own, so that the next build does not change them
        shaders = found.pop('rt/shaders') if config else None
        if config and R.is_link(box / 'rt/shaders'):
            os.rmdir(box / 'rt/shaders')
        R.sandbox(box.name, runtime, found)
        if config:
            shutil.copytree(shaders, box / 'rt/shaders', dirs_exist_ok=True)
    finally:
        R.SANDBOX, R.LINKED = keep
        if aside.exists():
            if R.is_link(data):
                os.rmdir(data)          # the link, not what it points to
            aside.rename(data)
    for d in R.LINKED:
        if (scene / 'HungerRedux' / d).is_dir():
            overlay(runtime / 'HungerRedux' / d, scene / 'HungerRedux' / d, box / 'HungerRedux' / d)
    overlay(runtime / 'rt/data', scene / 'rt/nothing' if (scene / 'rt/nothing').exists() else empty(box), data)
    for f in (scene / 'rt/data').glob('*.json') if (scene / 'rt/data').exists() else ():
        out = merged(f.name, json.loads((runtime / 'rt/data' / f.name).read_text(encoding='utf-8-sig')), json.loads(f.read_text(encoding='utf-8')))
        text = json.dumps(out, indent=2)
        if not (data / f.name).exists() or (data / f.name).read_text(encoding='utf-8') != text:
            (data / f.name).write_text(text, encoding='utf-8')
    for part in ('HungerRedux/maps', 'HungerRedux/scripts', 'rt/scenes'):
        for f in (scene / part).rglob('*') if (scene / part).exists() else ():
            if f.is_file():
                R.refresh(f, box / f.relative_to(scene))
    for f in (scene / 'HungerRedux').glob('*.*') if (scene / 'HungerRedux').exists() else ():
        if f.is_file():
            R.refresh(f, box / 'HungerRedux' / f.name)
    if config:
        # cvar_editor.cfg is read last: without it an old userconfig.cfg wins
        for f in ('config.cfg', 'rt.cfg', 'video.cfg', 'userconfig.cfg', 'cvar_editor.cfg'):
            if (runtime / 'HungerRedux' / f).exists():
                shutil.copy2(runtime / 'HungerRedux' / f, box / 'HungerRedux' / f)
    return box


def empty(box):
    e = box / 'empty'
    e.mkdir(exist_ok=True)
    return e


if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    print(stage(Path(a[0]).resolve(), Path(a[1]).resolve(), Path(a[2]).resolve(), Path(__file__).resolve().parents[2], '--config' in sys.argv))
