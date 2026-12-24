# Regression tests

`tools/regress.py` runs the game by itself and compares what happens with a
saved baseline. Run it before and after a change:

```powershell
python tools/regress.py            # the deployed game
python tools/regress.py --built    # the last build, before it is deployed
```

| Check | What it does | What it catches |
| --- | --- | --- |
| `script` | Runs `tools/regress-script.lua`, which checks itself, saves in the middle of its stages, and edits a script while the game runs | Broken Lua functions, scripts that don't survive a saved game |
| `room` | Walks through a test room made in Blender: stairs, slopes, ladder, water, door, crate, zombie, save and load. Once in the middle of the world, once 20,000 units away. Then falls, shoots and splashes there, looks for the sounds and effects, and lets a trigger switch the lamps. Compares pictures of the room, also after a visit to an original map and to F10 | Broken or invisible Blender maps, positions that are cut off in large worlds, missing blood, trails, splashes and sounds |
| `edit` | Two copies of the test room in one map: finds and closes a hole, drags one room away, connects the two, walks through, undo and redo, a bend with water, saved game, restart, and the written `.glb`. In a second game things of a small library that the test makes itself: placed on the floor, on a table and at a wall, solid, copied, moved, undone, a lamp and its light, own files, saved game, restart | A map editor that leaves holes, walls that are only seen or only felt, edits that are lost |
| `world` | Loads every map without graphics and lets it run for three seconds | Crashes, missing or changed entities, changed collision, new console errors |
| `blender` | Makes Blender projects of two maps, writes them back and asks the same questions | A project that loses entities, or walls that move on the way through Blender |
| `convert` | Converts five maps to `.glb`, joins two of them, and asks them the questions that `world` recorded in the originals | A worse converter: missing entities, other collision, water that is not wet |
| `play` | Opens three small windows, walks the same path in every map, saves, loads and changes level | Changed movement, broken saves and level changes, black or very different pictures |

Leave the `play` windows alone while they run. A window that falls silent for
25 seconds is closed and reported as stuck.

## When something differs

If the change was not intended, it is a regression. If it was, save the new
state as the baseline:

```powershell
python tools/regress.py --accept
python tools/regress.py world --maps they18,they23 --accept    # only these
```

The baseline describes the mod's maps, so it is in the private content
repository under `.workspace/regress`. Commit it together with the change.

## What it cannot tell

- Whether a fight, a scripted scene or a puzzle still works from start to end
- How the game feels, sounds, or performs (`tools/Bench.ps1` measures speed)
- Small visual changes: pictures are compared at 64 by 36 pixels

## How it works

The game code has two console commands for this, in `dlls/regress.cpp` of the
SDK. Both need `sv_cheats 1`. `test_run` writes the reports of the `world`
check. `test_state` prints the player's position and the number of entities.

Each process runs in its own folder under `work/regress`, with links to the
runtime's data and its own settings and saves. The playtest runtime is only read.

Collision queries use fixed positions, so the same ones can later be put to a
different collision system and the answers compared.

`s_trace 1` prints every sound that starts, and `cl_fx_trace 1` every trail,
blood spray and splash.

`-meshcollision` on the command line of the game does that: original maps
collide as triangles, as maps from Blender do. `test_place <x> <y> <z> [yaw]
[pitch]` puts the player somewhere for a test.

## Out of the way

Tests start the game with `XASH_QUIET=1` in the environment. Its window then opens to the right of all screens, never takes
the focus, the keyboard or the mouse, shows no console window and no error pop-up (errors are in `output.txt` of the test
folder), and runs at a lower priority. A game started by hand is not affected. To watch a test, remove the variable in
`started_in` of `tools/regress.py`.
