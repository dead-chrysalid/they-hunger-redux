"""Puts tried maps and the programs of this worktree into the live game. What is replaced is kept.

    python tools/golive.py whole-try [--away church valley ...]

FROM (work/<name>) is a game folder made by worlds.py or mega.py that was played and approved. Its big maps, their light and texture settings and
worlds.txt go into the content of the live game (work/lighting), the programs come from this worktree's build. So does everything else in FROM that the
live game does not have or has differently: sounds, models, pictures, settings of the renderer. That is also copied into repos/content, to be committed. --away: maps that aren't needed any more, moved to the
backup. The player's settings stay as they are.
"""
import argparse
import datetime
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / 'scenes')]
import map_edits            # noqa: E402
import mega                 # noqa: E402
import regress as R         # noqa: E402
import stage                # noqa: E402

RUNTIME = R.ROOT / R.STATE['runtime']


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('source')
    ap.add_argument('--away', nargs='*', default=[])
    ap.add_argument('--saves-away', action='store_true')
    ap.add_argument('--without', nargs='*', default=[], help='maps of FROM that do not go live')
    a = ap.parse_args()
    source = R.ROOT / 'work' / a.source
    content = (RUNTIME / 'HungerRedux').resolve()
    looks, data = (RUNTIME / 'rt/scenes').resolve(), (RUNTIME / 'rt/data').resolve()
    running = subprocess.run(['powershell', '-NoProfile', '-Command', "(Get-Process xash3d -ErrorAction SilentlyContinue).Path"], capture_output=True, text=True).stdout.splitlines()
    for path in running:
        if path and Path(path).parts[:len(RUNTIME.parts)] == RUNTIME.parts or str(source) in path:
            sys.exit(f'{path} is running. Nothing changed')
    programs = {n: f for n, f in R.binaries(RUNTIME, True).items() if HERE.parent in f.parents}
    if len(programs) < 7:
        sys.exit(f'not everything is built here, only {", ".join(programs)}. Nothing changed')
    # what was changed with F10, here and there, is kept
    maps = [d.name for d in (source / 'HungerRedux/maps').iterdir() if (d / 'world.glb').exists() and d.name not in a.without]
    for folder in (RUNTIME, source):
        map_edits.keep_library(folder)
    for name in maps:
        m = mega.Map(name)
        if not m.layout:
            continue
        for folder in (RUNTIME, source):
            map_edits.keep(folder, m)
        if (source / 'HungerRedux/maps' / name / 'source/base.glb').read_bytes() == (m.out / 'world.glb').read_bytes():
            map_edits.install(source / 'HungerRedux/maps' / name, m)
        elif map_edits.read(map_edits.file_of(m)):
            sys.exit(f'{name}: there are changes from F10, but {source.name} has another version of the map than work/maps. Make the folder again. Nothing changed')
    keep = RUNTIME / f'before-deploy-{datetime.datetime.now():%Y-%m-%d-%H%M}'
    keep.mkdir()

    def put(new, old, name):
        """old goes to the backup, new takes its place"""
        if old.exists():
            (keep / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.move(str(old), str(keep / name))
        if new:
            (shutil.copytree if new.is_dir() else shutil.copy2)(new, old)
    for name, new in programs.items():
        put(new, (content.parent if name.startswith('HungerRedux') else RUNTIME) / name, name)
    for m in maps:
        put(source / 'HungerRedux/maps' / m, content / 'maps' / m, f'HungerRedux/maps/{m}')
        put(source / 'rt/scenes' / m, looks / m, f'rt/scenes/{m}')
        if (source / 'rt/data/scenes' / m).exists():
            put(source / 'rt/data/scenes' / m, data / 'scenes' / m, f'rt/data/scenes/{m}')
    put(source / 'HungerRedux/maps/worlds.txt', content / 'maps/worlds.txt', 'HungerRedux/maps/worlds.txt')
    library = R.ROOT / 'repos/content/HungerRedux/assets'
    if library.exists():
        put(library, content / 'assets', 'HungerRedux/assets')
    # what belongs to the maps and is not a map
    repository, others = R.ROOT / 'repos/content', []
    kept = {'save', 'config.cfg', 'video.cfg', 'rt.cfg', 'userconfig.cfg', 'console_history.txt', 'maps', 'cl_dlls', 'dlls', 'logs', 'screenshots'}
    for top, where in (('HungerRedux', content), ('rt/data', data)):
        for folder, _, names in os.walk(source / top, followlinks=True):
            for n in names:
                f = Path(folder) / n
                rel = f.relative_to(source / top)
                if rel.parts[0] in kept or rel.parts[0] == 'scenes' or '.bak' in n:
                    continue
                old = where / rel
                if old.exists() and (os.path.samefile(f, old) or f.read_bytes() == old.read_bytes()):
                    continue
                old.parent.mkdir(parents=True, exist_ok=True)
                put(f, old, f'{top}/{rel.as_posix()}')
                copy = repository / top / rel
                copy.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(f, copy)
                others.append(rel.as_posix())
    print(f'{len(others)} other files')
    for m in a.away:
        put(None, content / 'maps' / m, f'HungerRedux/maps/{m}')
        put(None, looks / m, f'rt/scenes/{m}')
        put(None, data / 'scenes' / m, f'rt/data/scenes/{m}')
    if a.saves_away:
        put(None, content / 'save', 'HungerRedux/save')
        (content / 'save').mkdir()
    different = [n for n, f in programs.items() if f.is_file() and f.read_bytes() != ((content.parent if n.startswith('HungerRedux') else RUNTIME) / n).read_bytes()]
    print(f'{len(maps)} maps and {len(programs)} programs are live in {RUNTIME}: {", ".join(maps)}\nbefore: {keep}' + (f'\nNOT THE SAME: {different}' if different else ''))


if __name__ == '__main__':
    sys.exit(main())
