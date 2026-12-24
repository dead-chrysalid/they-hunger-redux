"""Back up everything that was authored for the project and cannot be downloaded or rebuilt.

    python tools/backup.py E:/TheyHungerRedux-backup

Run it as often as you like: large files go into archives, and each run adds one
with only what is new. Archives are packed on this computer first, because USB
sticks are slow with many small files. The folder holds the full git history of
every repository, so older states stay reachable.
"""
import argparse
import concurrent.futures as cf
import datetime
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

# the main checkout, also when this runs from a worktree
ROOT = Path(subprocess.run(['git', '-C', str(Path(__file__).resolve().parent), 'rev-parse', '--path-format=absolute',
                            '--git-common-dir'], capture_output=True, text=True, check=True).stdout.strip()).parent
REPOS = {
    'tooling': ROOT,
    'content': ROOT / 'repos/content',
}
ARCHIVES = ROOT / 'archives'           # packed old folders, never changed again
LIVE = ROOT / 'work/lighting'          # the data folder every runtime links to
SETTINGS = ['config.cfg', 'rt.cfg', 'video.cfg', 'userconfig.cfg', 'cvar_editor.cfg']

RESTORE = """# They Hunger Redux backup

Updated by `tools/backup.py`; `manifest.json` lists the branch heads.

| Folder | Contents |
| --- | --- |
| `bundles/` | One file per git repository, with all branches and tags |
| `packs/` | The large files of the content repository (maps, models, textures, sounds) and the baked lightmaps, which are not in git. Every archive is needed; the numbers give the order |
| `archives/` | The old separate repositories and game folders, packed. Not needed to go on working |
| `loose.tar` | Game settings, workspace notes, Claude's memory, uncommitted work |

## Restore

```powershell
$b = 'E:\\TheyHungerRedux-backup'
git clone "$b\\bundles\\tooling.bundle" they-hunger-redux
cd they-hunger-redux
git clone --no-checkout "$b\\bundles\\content.bundle" repos\\content
mkdir restored
Get-ChildItem "$b\\packs\\*.tar" | Sort-Object Name | ForEach-Object { tar -xf $_.FullName -C restored }
robocopy restored\\lfs repos\\content\\.git\\lfs\\objects /E /MOVE
git -C repos\\content checkout master
```

`git -C <repo> branch -r` lists the other branches. The code repositories are
also on GitHub under `dead-chrysalid`. `docs/BUILDING.md` covers the SDKs.
Lightmaps are in `restored/lightmaps`; each belongs in `rt/scenes/<map>/`.
"""


def git(repo, *args, check=True):
    r = subprocess.run(['git', '-C', str(repo), *args], capture_output=True)
    if check and r.returncode:
        raise SystemExit(f'git {" ".join(args)} failed in {repo}:\n{r.stderr.decode(errors="replace")}')
    return r.stdout.decode('utf-8', 'replace')


def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while block := f.read(1 << 22):
            h.update(block)
    return h.hexdigest()


def deliver(src, dst):
    """Move a finished file to the drive and check what arrived there."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    # /J bypasses the file cache, so the check below reads the drive and not memory
    done = subprocess.run(['robocopy', str(src.parent), str(dst.parent), src.name, '/J', '/R:2', '/W:2', '/NP', '/NJH', '/NJS'],
                          capture_output=True)
    if done.returncode >= 8 or digest(src) != digest(dst):
        dst.unlink(missing_ok=True)
        raise SystemExit(f'{dst} was not written correctly. Try again, or try another drive.')
    src.unlink()


def bundle(name, repo, dest, tmp):
    heads = git(repo, 'for-each-ref', '--format=%(refname) %(objectname)', 'refs/heads', 'refs/tags')
    out, stamp = dest / 'bundles' / f'{name}.bundle', dest / 'bundles' / f'{name}.heads'
    if out.exists() and stamp.exists() and stamp.read_text() == heads:
        return f'{name}: unchanged'
    made = tmp / out.name
    git(repo, 'bundle', 'create', str(made), '--branches', '--tags', 'HEAD')
    git(repo, 'bundle', 'verify', str(made))
    deliver(made, out)
    stamp.write_text(heads)
    return f'{name}: {out.stat().st_size / 1e6:.0f} MB, {len(heads.splitlines())} branches and tags'


def packed(dest):
    """What the archives on the drive hold: name in the archive -> SHA-256 of the file."""
    held = {}
    for index in sorted((dest / 'packs').glob('*.json')):
        if index.with_suffix('.tar').exists():
            held.update(json.loads(index.read_text())['files'])
    return held


def pack(repo, dest, tmp):
    """Put every large file that the drive does not have yet into one new archive."""
    held, new, missing = packed(dest), {}, []
    store = repo / '.git/lfs/objects'
    for line in git(repo, 'lfs', 'ls-files', '--all', '--long').splitlines():
        oid, name = line.split(' ', 1)
        inside = f'lfs/{oid[:2]}/{oid[2:4]}/{oid}'
        if inside in held or inside in new:
            continue
        src = store / oid[:2] / oid[2:4] / oid
        if src.exists():
            new[inside] = (src, oid)
        else:
            missing.append(name[2:])
    maps = sorted((LIVE / 'rt/scenes').glob('*/*.lightmap'))
    with cf.ThreadPoolExecutor(8) as pool:
        for src, sha in zip(maps, pool.map(digest, maps)):
            if held.get(f'lightmaps/{src.name}') != sha:
                new[f'lightmaps/{src.name}'] = (src, sha)
        # a damaged original must not be passed on
        for (src, oid), sha in zip(new.values(), pool.map(digest, [v[0] for v in new.values()])):
            if sha != oid:
                raise SystemExit(f'{src} is damaged on this computer: its checksum is wrong')
    if not new:
        return f'large files: nothing new, {len(held)} on the drive', missing

    number = len(list((dest / 'packs').glob('*.tar'))) + 1
    made = tmp / f'{number:03d}-{datetime.date.today()}.tar'
    with tarfile.open(made, 'w') as tar:
        for inside, (src, _) in new.items():
            tar.add(src, inside)
    size = made.stat().st_size
    deliver(made, dest / 'packs' / made.name)
    (dest / 'packs' / made.with_suffix('.json').name).write_text(
        json.dumps({'sha256': digest(dest / 'packs' / made.name), 'files': {k: v[1] for k, v in new.items()}}))
    return f'large files: {len(new)} new in packs/{made.name}, {size / 1e9:.1f} GB', missing


def verify(dest):
    for index in sorted((dest / 'packs').glob('*.json')):
        good = digest(index.with_suffix('.tar')) == json.loads(index.read_text())['sha256']
        print(f'{index.stem}.tar: {"intact" if good else "DAMAGED"}')
        if not good:
            raise SystemExit(1)


def worktrees():
    """Every checkout, with whether it holds uncommitted work."""
    for name, repo in REPOS.items():
        for line in git(repo, 'worktree', 'list', '--porcelain').splitlines():
            if line.startswith('worktree '):
                yield name, Path(line[9:])


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def loose(dest, tmp):
    notes = []
    base = tmp / 'loose'
    for f in SETTINGS:
        if (LIVE / 'HungerRedux' / f).exists():
            copy(LIVE / 'HungerRedux' / f, base / 'settings' / f)
    for f in ('AGENTS.md', 'CLAUDE.md'):
        if (ROOT.parent / f).exists():
            copy(ROOT.parent / f, base / 'workspace' / f)
    copy(ROOT / 'work/active-feature.json', base / 'workspace/active-feature.json')
    memory = Path.home() / '.claude/projects/D--Modding-theyhunger-They-Hunger-Redux/memory'
    for f in memory.glob('*.md'):
        copy(f, base / 'claude-memory' / f.name)
    for f in (Path.home() / 'Desktop').glob('modernization_roadmap.md'):
        copy(f, base / 'workspace' / f.name)

    for name, tree in worktrees():
        if not tree.exists():
            continue
        status = git(tree, 'status', '--porcelain', '--ignore-submodules=all', check=False).strip()
        if not status:
            continue
        out = base / 'uncommitted' / tree.name
        out.mkdir(parents=True, exist_ok=True)
        patch = subprocess.run(['git', '-C', str(tree), 'diff', 'HEAD', '--binary', '--ignore-submodules=all'],
                               capture_output=True).stdout
        (out / 'changes.patch').write_bytes(patch)
        new = [f for f in git(tree, 'ls-files', '-z', '--others', '--exclude-standard').split('\0') if f]
        with tarfile.open(out / 'new-files.tar', 'w') as tar:
            for f in new:
                tar.add(tree / f, f)
        (out / 'base.txt').write_text(f'{name} {git(tree, "rev-parse", "HEAD")}')
        notes.append(f'uncommitted work in {tree.name}: saved as a patch')
    with tarfile.open(tmp / 'loose.tar', 'w') as tar:
        tar.add(base, 'loose')
    deliver(tmp / 'loose.tar', dest / 'loose.tar')
    return notes


def unsaved_live_edits():
    """Files the in-game editor changed that are not in the content repository yet."""
    repo = REPOS['content']
    found = []
    tracked = git(repo, 'ls-files', '-z', 'HungerRedux/pickups', 'HungerRedux/mapfixes', 'rt/data', 'rt/scenes').split('\0')
    # a map script is new content that the repository may not know yet
    scripts = [*(LIVE / 'HungerRedux/maps').glob('*/script.lua'), *(LIVE / 'HungerRedux/scripts').glob('**/*.lua')]
    tracked += [f.relative_to(LIVE).as_posix() for f in scripts]
    for f in tracked:
        if not f.endswith(('.txt', '.json', '.gltf', '.lua')) or not (LIVE / f).exists():
            continue
        a, b = (repo / f).read_bytes() if (repo / f).exists() else b'', (LIVE / f).read_bytes()
        if a != b and a.replace(b'\r\n', b'\n') != b.replace(b'\r\n', b'\n'):
            found.append(f)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dest', type=Path)
    ap.add_argument('--verify', action='store_true', help='only check the archives that are already there')
    args = ap.parse_args()
    dest = args.dest
    if not Path(dest.anchor).exists():
        raise SystemExit(f'{dest.anchor} is not available. Is the drive plugged in?')
    if args.verify:
        verify(dest)
        return 0
    dest.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='backup-', dir=ROOT / 'work') as tmp:
        return write(dest, Path(tmp))


def write(dest, tmp):
    problems = [f'live edit not in the content repository: {f}' for f in unsaved_live_edits()]
    with cf.ThreadPoolExecutor(len(REPOS)) as pool:
        for line in pool.map(lambda kv: bundle(*kv, dest, tmp), REPOS.items()):
            print(line, flush=True)
    summary, missing = pack(REPOS['content'], dest, tmp)
    print(summary, flush=True)
    # superseded bakes of old branches were cleaned up; the current ones are packed above
    old_bakes = [f for f in missing if f.endswith('.lightmap')]
    if old_bakes:
        print(f'not kept: {len(old_bakes)} old versions of baked lightmaps')
    problems += [f'large file missing on this computer: {f}' for f in missing if f not in old_bakes]
    for f in ARCHIVES.rglob('*') if ARCHIVES.exists() else ():
        there = dest / 'archives' / f.relative_to(ARCHIVES)
        if f.is_file() and not (there.exists() and there.stat().st_size == f.stat().st_size):
            made = tmp / f.name
            shutil.copy2(f, made)
            deliver(made, there)
            print(f'archives: {f.name}', flush=True)
    for note in loose(dest, tmp):
        print(note)

    (dest / 'RESTORE.md').write_text(RESTORE, encoding='utf-8')
    heads = {n: git(r, 'for-each-ref', '--format=%(refname:short) %(objectname:short)', 'refs/heads', 'refs/tags').splitlines()
             for n, r in REPOS.items()}
    (dest / 'manifest.json').write_text(json.dumps(
        {'updated': datetime.datetime.now().isoformat(timespec='seconds'), 'heads': heads, 'problems': problems}, indent=2))
    for p in problems[:20]:
        print('WARNING:', p)
    if len(problems) > 20:
        print(f'WARNING: and {len(problems) - 20} more, see manifest.json')
    print('Backup finished:', dest)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
