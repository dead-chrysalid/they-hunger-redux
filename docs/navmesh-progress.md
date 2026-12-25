# Progress of the navmeshes

Branch `navmesh`, worktree `work/navmesh-src`. For whoever goes on: the rules are in [parallel-work.md](parallel-work.md), the task in
[map-migration-plan.md](map-migration-plan.md), "7. Navmeshes and sound".

## Decided

**No Recast and Detour, something of our own.** (So nobody has to download anything.)

- Recast turns triangles into voxels and guesses from them where a body of a certain size fits. Our monsters move by our own rules
  (`sv_move.c` with `mesh_trace.c`: thin feet on slopes, wide against walls, square on flat ground, steps of 18). The two would disagree at
  every slope and edge, and a monster gets stuck exactly where they do.
- So the ground is explored by the same movement code: a box of the size of the monster is put down where monsters, things and players
  stand, and takes steps of 16 units to all sides, as `CheckLocalMove` does. What it reaches can be reached, by definition. Places next to
  each other become rectangles (as in the bots of Counter-Strike), the search runs over those.
- Doors and crates: each place knows which moving objects stand in it. Recast would need its tile cache for that and tiles built anew while playing.
- On 2026-12-25, when this was finished, word came that Recast and Detour 1.6.0 may be downloaded. It was **not** downloaded: ours works in all five
  maps, needs no foreign code or licence, and the faults that were found on the way were all of the kind above: steps between the treads of an open
  staircase, corners over a slit, a body that catches on a ledge. Recast would not have known about any of them. The two were not measured against
  each other. Recast would be worth another look for ground that changes its shape while playing, or for crowds that avoid each other (DetourCrowd).

**Where it plugs in**

- Engine, `common/nav_build.c`: makes `world.nav` next to `world.vis`, in background threads, thrown away when triangles or objects changed.
- Game code, `sdk/dlls/navmesh.cpp`: loads it, finds ways, doors, drawing. `BuildRoute` asks it first; the straight line, walking around things
  and the nodes stay as they were for everything the navmesh cannot answer, and for `.bsp` maps. Hiding (`FindCover`, `BuildNearestRoute`)
  takes places of the navmesh where no nodes are near.
- Sizes: 24 (headcrab, chicken, hand), 32 (people, zombies, houndeyes), 64 (alien grunts, bullsquids, bulls). A map from Blender collides with the exact size
  of the monster, there are no hulls of fixed sizes any more.

## State

**Done on 2026-12-25, waits for Neon to play and for the merge.** How it works and all commands: [navmesh.md](navmesh.md).

To try: `work/navmesh-try/StartGame.cmd` (the whole game with the five big maps and the navmesh files). In the console `nav_show 2`, then look at a
monster; `nav_use 0` brings the nodes back to compare. Its big maps are those of 2026-12-25, 00:30, from `work/all-try`: the newer ones in `work/maps`
have their trees as `th_tree`, which only the programs of `assets` know. Here one would neither see them nor bump into them.

## Results

Without graphics, the same random places with nodes and with the navmesh, all five big maps as they are in `work/maps` (02:26 to 02:39), **with solid
trees**: `tree_colliders.cpp` of `assets` was put into the build for the test only. "Arrive" can never be everything: some places lie behind locked
doors, on ledges or in closed rooms.

| | episode1 | episode2 | episode3a | episode3b | finale | together |
| --- | --- | --- | --- | --- | --- | --- |
| 100 walkers each (20 small, 60 people, 20 large), nodes | 68 | 72 | 65 | 66 | 46 | 317 of 500 |
| the same, navmesh | 74 | 84 | 72 | 73 | 70 | **373** |
| arrive only with nodes | 0 | 0 | 0 | 0 | 0 | 0 |
| 25 real zombies each after a player, nodes | 15 | 7 | 18 | 9 | 13 | 62 of 125 |
| the same, navmesh | 18 | 11 | 22 | 14 | 15 | **80** |
| arrive only with nodes | 0 | 0 | 0 | 1 | 1 | 2 |
| longest search, ms (average 0.03 to 0.05) | 1.79 | 0.50 | 0.68 | 0.16 | 0.24 | |

The two that arrive only with nodes had met another monster and fought it (the test says so now: "is after ... instead"). Fights also make the numbers of
the zombies differ by a few from one run to the next; those of the walkers hardly do.

- **The swamp**, where there are hardly any nodes: 13 of 14 zombies arrive, 4 with nodes. **The part around the start of episode one**: 18 of 20 against 15.
- **A crate falls on the way** of a walking zombie: 46 of 62 get past it, 34 with nodes. Of all 100
  in this test 69 arrive against 51; two only with nodes, both fought somebody else.
- `regress.py --built script`: no differences.
- The next points were measured before the trees were solid, and not again:
- **Walls broken and doors opened**: the way is used at once.
- **Finding cover**: 298 of 400 places, 143 with nodes. With the time limit per frame reached still 250.
- **Saved in the middle of a chase and loaded**: the zombie goes on (finale, with graphics).
- Slopes: before, 77 % of the steps of people on slopes of 40 degrees were refused in episode one, now 1 %.
- Headcrabs (36) and bulls (24) after a player: never worse than with nodes.
- Time to make the file: 2 to 25 seconds in the background, 1.4 to 6 MB each.

**What the solid trees brought to light** (the measurement before had none of the 341 trunks): a gap beside a door or a crate that is narrower than the
grid counted as "no way", now the monster tries it as before; the detour around somebody allowed bodies to touch, the engine does not, so a zombie went to
and fro before a Barney; the same detour gave up in large open places, because it only looks 500 units far and the goal lay farther away.

**Not tested**: played by hand; the speed of the picture while the file is made for the first time; trains and lifts while monsters want to use them (they
are only ground while they stand at their first place); squads of soldiers in a fight; the other parts of `regress.py`.

## Known

- The mesh does not know ladders. Monsters never used them.
- Monsters without the ability to open doors (zombies) stand before a closed door, as in the original.
- A very large monster (64 wide) can get stuck on steep edges: 1 of 100 cases in the test.
- When the player cannot be seen from a place, a monster that found no way waits until he can (`TASK_WAIT_PVS`). That is original behaviour.
- `nav_show` shows ground, not the state of doors: closed ones count as open for the colours, the text names them.

## For the merge

- **Engine and game DLL belong together, and the client DLL has the drawing**: `engine` and `sdk` have to be built. No change in `rtgl1`, `mainui`, in the
  client API or in saved games.
- **A new file per big map**: `maps/<map>/world.nav`. Without it the game makes it on the first start. `python tools/mega.py nav <map>` makes it for
  `work/maps/<map>/baked`; those there now fit the maps there now, with solid trees. After changes of a map: again, or leave it to the game.
  `golive.py` takes it along, it copies the whole folder of a map.
- **Trees (`th_tree`, branch `assets`)**: a trunk is a fixed obstacle. `nav_build.c` reads `trunk` and `trunkheight` from the entities of the map, not from
  the running game, so the file is the same with programs that do not know the class, and should be made again when a tree of the map has moved. Nothing to do at the merge.
  Not tried, because it needs both branches: trees moved in F10, and a tree that F10 puts there new. As long as it is not in the entity text of the map, the file does not know
  it, and monsters only go around it when they bump into it. If `CTree` gets other keys or another size, `Nav_ReadEntities` has to follow.
- **The one conflict with `assets` is `tools/mega.py`**, in two places, both sides stay:
  the lines of the docstring (mine is the one with `nav finale`), and `choices` of `what`: all of theirs plus `'nav'`. What has merged by itself there and
  has to stay: `nav()` with `bake` ending in `return nav(m)`, `'nav': nav` in the table of commands in `main`, and the two places that copy
  `baked/world.nav` (`run`, `game_folder`). `mesh_edit.c` merges by itself; my part are the calls of `Nav_Stop` and `Nav_Again` beside those of `MeshVis_`.
  If `assets` has got new places since then that start or stop `MeshVis_`, the same belongs there.
- After the merge, once: `python tools/nav_check.py ways` (one minute, all five maps). "Only with nodes" must be 0.
- New user message `NavWay` (server to client), registered before `ImpactHit` in `player.cpp`.
- Old files that were changed, and why:

| File | Why |
| --- | --- |
| `engine/engine/server/sv_move.c` | `SV_CheckSlope`: monsters may stand on slopes and over slits, only in maps from Blender. This is the fix for "stuck on banks" and works without the rest |
| `engine/engine/common/model.c`, `mesh_edit.c`, `server/sv_main.c` | one line each: stop, start again, once per frame |
| `engine/engine/xash.vcxproj`, both `CMakeLists.txt` of the game | new files |
| `sdk/dlls/monsters.cpp` | `BuildRoute` and `FRefreshRoute` ask the navmesh first; doors and ledges in `AdvanceRoute`; `Move`; hiding places where the nodes have none. In `RouteSimplify` a mistake of the original: a point that must stay was counted twice, which left random memory in the route |
| `sdk/dlls/schedule.h` | three new flags for points of a route |
| `sdk/dlls/client.cpp`, `game.cpp`, `player.cpp` | calls once per map and frame, commands, message |
| `sdk/cl_dll/tri.cpp`, `cdll_int.cpp`, `hud.cpp` | calls of the drawing |
| `tools/mega.py` | `nav`; `bake` makes the file, too; test folders and game folders take it along |

- If somebody changes how monsters step (`sv_move.c`, `mesh_trace.c`), `Nav_CheckBottom` and `Nav_Stand` in `nav_build.c` must do the same, and
  `NAV_VERSION` in `shared/nav_file.h` goes up. `nav_check.py ways` shows at once when the two do not agree.

## Later, if wanted

- Nodes could go from the big maps, except those with a task for monsters. First Neon should have played with the navmesh.
