"""What Neon changes in F10 stays when a map is built again.

    python tools/map_edits.py keep work/editor            takes the changes made in this game folder -> mapsrc/<map>/edits.json
    python tools/map_edits.py show [map ...]              what is in there, and whether it still fits the map as it was built last

mega.py, worlds.py and golive.py do it by themselves: before a folder is written again, its changes are taken, and the new one gets them.
A folder remembers what was put into it (source/installed.json), so that changes from two folders come together: what was added or changed in
either is there, what was taken back in one is gone.
An object is found again by its name and place. When it is gone or stands somewhere else now, the change is not used, but stays in edits.json
under "lost" and is told.
"""
import json
import math
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import regress as R         # noqa: E402

KINDS = ('moves', 'props', 'ways', 'patches')
NEAR = 1.5          # units between where an object was and is


def key(kind, e):
    return (e['zone'], e['object']) if kind == 'moves' else json.dumps(e, sort_keys=True)


def plain(v):
    """60 and 60.0 are the same number, and the game writes seven digits"""
    if isinstance(v, dict):
        return {k: plain(x) for k, x in v.items()}
    if isinstance(v, list):
        return [plain(x) for x in v]
    if isinstance(v, (int, float)) and not isinstance(v, bool):
        v = round(float(v), 3) + 0.0
        return int(v) if v == int(v) else v
    return v


def read(path):
    return plain(json.loads(path.read_text(encoding='utf-8'))) if path.exists() else {}


def lists(d):
    return {k: d.get(k) or [] for k in KINDS}


def merge(mine, before, theirs):
    """mine: what is kept. theirs: a folder, which began with `before`"""
    out = {}
    for k in KINDS:
        now, was, new = ({key(k, e): e for e in d[k]} for d in (mine, before, theirs))
        for n in was.keys() - new.keys():
            now.pop(n, None)
        for n, e in new.items():
            if was.get(n) != e:
                now[n] = e
        out[k] = list(now.values())
    return out


def objects_of(facts):
    found = []
    for e in facts:
        v = e.get('v')
        if v:
            low, high = [min(p[k] for p in v) for k in range(3)], [max(p[k] for p in v) for k in range(3)]
            at = [(a + b) / 2 for a, b in zip(low, high)]
        elif e.get('at'):
            at = e['at']
        else:
            continue
        found.append((e['root'], e['name'], at))
    return found


def fit(edits, facts):
    """The changes with the names that the objects have now, and those that do not fit any more"""
    objects, base = objects_of(facts), lambda n: re.sub(r'\.\d+$', '', n)
    good, lost, used = [], [], set()
    for m in edits['moves']:
        # the same name first, then the same kind of name: Blender numbers them
        near = sorted((n != m['object'], base(n) != base(m['object']), math.dist(at, m['place']), n) for zone, n, at in objects
                      if zone == m['zone'] and (zone, n) not in used and math.dist(at, m['place']) < NEAR) if 'place' in m else []
        near = [c for c in near if not c[1]]
        if near:
            used.add((m['zone'], near[0][3]))
            good.append({**m, 'object': near[0][3]})
        else:
            lost.append(m)
    return {**edits, 'moves': good}, lost


def file_of(m):
    return m.source / 'edits.json'


def keep_library(folder):
    """Things that were added to the library or copied in the game"""
    library, new = R.ROOT / 'repos/content/HungerRedux/assets', Path(folder) / 'HungerRedux/assets'
    count = 0
    for f in new.glob('*/*') if new.is_dir() and library.is_dir() and new.resolve() != library.resolve() else ():
        to = library / f.relative_to(new)
        if f.is_file() and f.parent.name != 'import' and not to.exists():
            to.parent.mkdir(exist_ok=True)
            shutil.copy2(f, to)
            count += f.suffix == '.glb'
    if count:
        print(f'{count} new things of the library taken over')


def keep(folder, m, quiet=False):
    """Takes the changes from a game folder. Returns how many there were that nobody had"""
    source = Path(folder) / 'HungerRedux/maps' / m.name / 'source'
    if not (source / 'map.json').exists():
        return 0
    theirs, before = lists(read(source / 'map.json')), lists(read(source / 'installed.json'))
    if theirs == before:
        return 0
    mine = read(file_of(m))
    new = merge(lists(mine), before, theirs)
    every = lambda d: {k + json.dumps(e, sort_keys=True) for k in KINDS for e in d[k]}
    changed = len(every(theirs) ^ every(before))
    file_of(m).write_text(json.dumps({**{k: v for k, v in new.items() if v}, **({'lost': mine['lost']} if mine.get('lost') else {})}, indent=1), encoding='utf-8', newline='\n')
    # the folder counts as done
    (source / 'installed.json').write_text(json.dumps(theirs), encoding='utf-8')
    if not quiet:
        print(f'{m.name}: {changed} changes from F10 taken over')
    return changed


def document(m):
    """map.json for this map as it is built now, and what of it are changes"""
    zones = [{'name': n, 'file': 'base.glb', 'root': n, 'offset': [0, 0, 0]} for n in m.layout['areas']]
    saved = read(file_of(m))
    edits = {k: v for k, v in lists(saved).items()}
    facts = m.out / 'facts.json'
    if edits['moves'] and facts.exists():
        # what was lost may fit again
        edits, lost = fit({**edits, 'moves': edits['moves'] + (saved.get('lost') or [])}, json.loads(facts.read_text(encoding='utf-8')))
        for e in lost:
            print(f'{m.name}: a change from F10 does not fit any more: {e["zone"]}/{e["object"]} at {" ".join(f"{v:g}" for v in e.get("place", []))}')
        new = {**{k: v for k, v in edits.items() if v}, **({'lost': lost} if lost else {})}
        if new != saved:
            file_of(m).write_text(json.dumps(new, indent=1), encoding='utf-8', newline='\n')
    doc = {'format': 2 if edits['props'] or edits['moves'] else 1, 'zones': zones, 'ways': edits['ways'], 'patches': edits['patches']}
    doc.update({k: edits[k] for k in ('props', 'moves') if edits[k]})
    return doc, edits


def install(maps_folder, m):
    """maps_folder: .../HungerRedux/maps/<map>"""
    doc, edits = document(m)
    source = Path(maps_folder) / 'source'
    source.mkdir(parents=True, exist_ok=True)
    (source / 'map.json').write_text(json.dumps(doc, indent=1), encoding='utf-8')
    (source / 'installed.json').write_text(json.dumps(lists(edits)), encoding='utf-8')
    return sum(len(v) for v in edits.values())


def main():
    import mega as M
    maps = {p.parent.name: M.Map(p.parent.name) for p in M.BM.PROJECTS.glob('*/layout.json')}
    if sys.argv[1:2] == ['keep'] and len(sys.argv) == 3:
        folder = R.ROOT / sys.argv[2]
        keep_library(folder)
        print(sum(keep(folder, m) for m in maps.values()), 'changes')
    elif sys.argv[1:2] == ['show']:
        for n in sys.argv[2:] or maps:
            doc, edits = document(maps[n])
            if any(edits.values()):
                print(n + ': ' + ', '.join(f'{len(v)} {k}' for k, v in edits.items() if v))
                for e in edits['moves']:
                    print(f'  {e["zone"]}/{e["object"]}: ' + ('removed' if e.get('gone') else f'moved {e["shift"]}, turned {e["turn"]}'))
                for e in edits['props']:
                    print(f'  new: {e["asset"]} at {e["at"]} in {e["zone"]}')
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
