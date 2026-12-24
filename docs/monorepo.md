# One repository

| Folder | Contents |
| --- | --- |
| `engine/` | Xash engine and `ref_gl`, the bridge to the renderer |
| `sdk/` | Game code: `einar_amd64.dll` (server) and `client_amd64.dll` |
| `rtgl1/` | RayTracedGL1, the renderer, and its shaders |
| `mainui/` | Menu |
| `shared/` | Our own headers that more than one of them uses |
| `tools/`, `docs/` | Build, test, backup and asset tools; guides |

Not in git: `dependencies/` (SDL2, FidelityFX, NRD, SHARC), `repos/content` (the
private repository with maps, models and sounds) and `work/` (features).

## Working on something

A feature is one branch, one worktree with all the code, and one runnable game:

```powershell
tools\Feature.ps1 new -Name fog-fix        # work/fog-fix-src and work/fog-fix
tools\Feature.ps1 build                    # everything, or -Components sdk
python tools\regress.py --built            # with -NoDeploy above: test before deploying
tools\Feature.ps1 status
```

A new worktree has to be built completely once, about two minutes. The game
folders share their data, saves and settings; only programs and shaders differ,
and the two game DLLs are shared as well.

## Where it came from

The four repositories were joined in December 2026 with their full history, from
the state tagged `baseline-2026-12-22`. Their old commits keep their hashes.

- `git log -- engine/...` stops at the join. For older history of a file use
  `git log --follow` or `git blame`, or its old path without the folder.
- Changes from Xash RT or RayTracedGL1 upstream:
  `git fetch <url> <branch>`, then `git merge -X subtree=engine FETCH_HEAD`.
- Libraries are plain copies, see [THIRD_PARTY.md](../THIRD_PARTY.md).
- The old repositories and their worktrees are packed in `archives/legacy-2026-12-24`:
  a `.bundle` for each repository (`git clone <file>`), a `.zip` for what was never committed.

## Not adapted yet

`tools/StillHunger.*`, `project.json` and `sources.json`, the pipeline for
publishing a release, still describe four repositories. Do not use them until
they are converted: they would build the old code.
