"""Maps as Blender projects: put original maps together by hand and play the result.

    python tools/blender_map.py new valley they2 they3 they4 they5     make a project of these maps, next to each other
    python tools/blender_map.py open valley                            open it in Blender
    python tools/blender_map.py play valley                            write it into the game; then type "map valley" there
    python tools/blender_map.py play valley --cursor                   the same, but the player starts at the 3D cursor
    python tools/blender_map.py look valley FOLDER                     pictures of it

Projects are in the private content repository, .workspace/mapsrc/<name>.blend. See docs/joining-maps.md.
The first map has the start of the game, the sun and the settings.
"""
import argparse
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = Path(subprocess.run(['git', '-C', str(HERE), 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                           capture_output=True, text=True, check=True).stdout.strip()).parent
PROJECTS = ROOT / 'repos/content/.workspace/mapsrc'


def blender():
    """BLENDER=<path of blender.exe>, or the newest one that lies next to the workspace or is installed"""
    if os.environ.get('BLENDER'):
        return Path(os.environ['BLENDER'])
    found = [p for folder in (ROOT.parent.parent, ROOT.parent, Path('C:/Program Files/Blender Foundation')) for p in folder.glob('Blender*/blender.exe')]
    version = lambda p: [int(n) for n in re.findall(r'\d+', p.parent.name)]
    if not found:
        raise SystemExit('Blender not found. Set the variable BLENDER to its blender.exe')
    return max(found, key=version)


def run(script, *arguments, project=None):
    """Run a script of tools/blender in Blender, without a window."""
    command = [str(blender()), '-b', *([str(project)] if project else ['--factory-startup']), '--python-exit-code', '1', '-P', str(HERE / 'blender' / script), '--',
               *map(str, arguments)]
    done = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if done.returncode:
        raise SystemExit(f'Blender could not do it:\n{(done.stdout + done.stderr)[-3000:]}')
    return done.stdout


def converter():
    sys.path.insert(0, str(HERE))
    spec = importlib.util.spec_from_file_location('bsp_to_glb', HERE / 'bsp-to-glb.py')
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    return tool


def build(game, maps, project):
    """Maps -> a project. Returns the Joiner, which knows where they are"""
    tool = converter()
    j = tool.Joiner(game, maps, tool.Wads([game / 'HungerRedux', game / 'valve']), apart=True)
    glb = j.run()
    with tempfile.TemporaryDirectory() as folder:
        glb.write(Path(folder) / 'maps.glb')
        text = run('build_project.py', Path(folder) / 'maps.glb', project)
    return j, next((l[8:] for l in text.splitlines() if l.startswith('PROJECT ')), '')


def export(project, target, *options):
    """A project -> world.glb"""
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as folder:          # the game never sees half a file
        run('export_project.py', Path(folder) / 'world.glb', *options, project=project)
        os.replace(Path(folder) / 'world.glb', target)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('new', 'open', 'play', 'look'))
    ap.add_argument('name', help='what the new map is called')
    ap.add_argument('more', nargs='*', help='new: the original maps. look: a folder, then name x,y,z x,y,z for a picture from there to there')
    ap.add_argument('--cursor', action='store_true', help='play: start at the 3D cursor, to try a place out')
    args = ap.parse_args()
    game = ROOT / json.loads((ROOT / 'work/active-feature.json').read_text(encoding='utf-8-sig'))['runtime']
    maps, project = game / 'HungerRedux/maps', PROJECTS / f'{args.name}.blend'
    if not re.fullmatch(r'[a-z0-9_-]+', args.name):
        ap.error('the name may have small letters, digits, _ and -')
    if (maps / f'{args.name}.bsp').exists():
        ap.error(f'{args.name} is an original map, take another name')
    if args.what == 'new':
        if not args.more:
            ap.error('which maps?')
        for m in args.more:
            if not (maps / f'{m}.bsp').exists():
                ap.error(f'there is no {maps / m}.bsp')
        if project.exists():
            raise SystemExit(f'{project} exists. It may have your work: take another name, or move it away')
        project.parent.mkdir(parents=True, exist_ok=True)
        j, facts = build(game, args.more, project)
        print(f'{project}: {facts}')
        for w in j.warnings:
            print('  ' + w)
        return
    if not project.exists():
        ap.error(f'there is no {project}')
    if args.what == 'open':
        subprocess.Popen([str(blender()), str(project)], creationflags=getattr(subprocess, 'DETACHED_PROCESS', 0))
    elif args.what == 'play':
        target, base = maps / args.name / 'world.glb', maps / args.name / 'source/base.glb'
        if (base.parent / 'map.json').exists():
            # it was changed in the game: that is kept in map.json and done again with the new version
            if base.exists():
                shutil.copy2(base, base.with_name('base.bak.glb'))
            target = base
            print('This map is edited in the game, too. What was moved, connected and closed there stays (source/map.json)')
        export(project, target, *(['cursor'] if args.cursor else []))
        print(f'{target}: {target.stat().st_size / 1e6:.1f} MB. In the game: map {args.name}')
    else:
        folder = Path(args.more[0]) if args.more else Path(tempfile.gettempdir()) / f'look-{args.name}'
        folder.mkdir(parents=True, exist_ok=True)
        run('look.py', folder, *args.more[1:], project=project)
        print(folder)


if __name__ == '__main__':
    sys.exit(main())
