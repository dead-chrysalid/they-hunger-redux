"""The bug reports of the player (key T in the game).

    python tools/reports.py                        list those that are not finished
    python tools/reports.py --all
    python tools/reports.py show NAME              everything about one, with what stands there in the mega map
    python tools/reports.py fixed NAME what was done
    python tools/reports.py checked NAME

In the game, "bug_goto NAME" goes to the place. Reports are in HungerRedux/reports of each game folder; states: new, fixed, checked.
"""
import json
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import regress as R             # noqa: E402


def folders():
    """The real folders, once each: many game folders are links to the same one"""
    found = {}
    for f in (R.ROOT / 'work').glob('*/HungerRedux/reports'):
        if f.parents[1].parent == R.SANDBOX:
            continue
        found[f.resolve()] = f
    return found.values()


def read(folder):
    r = {'folder': folder, 'lines': (folder / 'report.txt').read_text(encoding='utf-8', errors='replace').splitlines()}
    for l in r['lines']:
        k, _, v = l.partition(' ')
        r.setdefault(k, v)
    return r


def everything():
    return sorted((read(f.parent) for folder in folders() for f in folder.glob('*/report.txt')), key=lambda r: r['folder'].name[-15:])


def find(name):
    hits = [r for r in everything() if name in r['folder'].name]
    if len(hits) != 1:
        raise SystemExit(f'{len(hits)} reports have {name} in their name')
    return hits[0]


def set_state(r, state, words):
    lines = [f'state {state}' if l.startswith('state ') else l for l in r['lines']]
    (r['folder'] / 'report.txt').write_text('\n'.join(lines + ([f'{state}: {words}'] if words else [])) + '\n', encoding='utf-8')


def near(r):
    """Which area of the mega map it is, and what stands around the place that was looked at"""
    facts = R.ROOT / 'work/maps' / r['map'] / 'facts.json'
    aim = re.match(r'(-?[\d.]+) (-?[\d.]+) (-?[\d.]+)', r.get('aim', ''))
    if not facts.exists() or not aim:
        return
    p, hits = np.array([float(x) for x in aim.groups()]), []
    for e in json.loads(facts.read_text()):
        if 'v' in e:
            v = np.array(e['v'])
            # the nearest face by its box
            best = min((float(np.linalg.norm(np.maximum(np.maximum(v[f].min(0) - p, p - v[f].max(0)), 0))), m) for f, m in zip(e['f'], e['m'])) if e['f'] else (1e9, '')
        else:
            best = float(np.linalg.norm(np.array(e['at']) - p)), ''
        hits.append((*best, e['root'], e['name'], e['keys'].get('classname', '')))
    for d, m, root, name, c in sorted(hits)[:12]:
        print(f'    {d:6.1f}  {root}  {name}  {c}  {m}')


def main():
    a = sys.argv[1:]
    if a and a[0] in ('fixed', 'checked', 'new'):
        r = find(a[1])
        set_state(r, a[0], ' '.join(a[2:]))
        print(r['folder'].name, a[0])
    elif a and a[0] == 'show':
        r = find(a[1])
        print(r['folder'], *r['lines'], sep='\n')
        near(r)
    else:
        for r in everything():
            if '--all' in a or r.get('state') != 'checked':
                print(f'{r.get("state", "?"):8} {r["folder"].name}  {r.get("text", "")}')


if __name__ == '__main__':
    main()
