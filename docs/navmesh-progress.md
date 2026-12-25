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
monster; `nav_use 0` brings the nodes back to compare. Its `episode1` is the version of 00:29 with baked light, not the newer one of 02:39 without.

## Results

Without graphics, the same random places with nodes and with the navmesh, all five big maps. "Arrived" can never be everything: some places lie
behind locked doors, on ledges or in closed rooms.

| | episode1 | episode2 | episode3a | episode3b | finale | together |
| --- | --- | --- | --- | --- | --- | --- |
| 100 walkers each (20 small, 60 people, 20 large), nodes | 75 | 63 | 61 | 67 | 48 | 314 of 500 |
| the same, navmesh | 79 | 74 | 68 | 77 | 71 | **369** |
| arrive only with nodes | 0 | 0 | 0 | 0 | 0 | 0 |
| 25 real zombies each after a player, nodes | 18 | 14 | 15 | 13 | 12 | 72 of 125 |
| the same, navmesh | 20 | 17 | 19 | 18 | 20 | **94** |
| arrive only with nodes | 0 | 0 | 0 | 0 | 0 | 0 |
| longest search, ms (average 0.01 to 0.03) | 0.74 | 0.25 | 0.27 | 0.15 | 0.15 | |

(The order of the maps inside a row is the order in which the test prints them.)

- **The swamp**, where there are hardly any nodes: 12 of 14 zombies arrive, 4 with nodes. **The part around the start of episode one**: 17 of 20 against 16;
  one arrived only with nodes, a Barney stood in the way.
- **A crate falls on the way** of a walking zombie: 75 of 101 get past it, 60 with nodes. The others are corridors that the crate fills.
- **Walls broken and doors opened**: the way is used at once.
- **Finding cover**: 298 of 400 places, 143 with nodes. With the time limit per frame reached still 250.
- **Saved in the middle of a chase and loaded**: the zombie goes on (finale, with graphics).
- Slopes: before, 77 % of the steps of people on slopes of 40 degrees were refused in episode one, now 1 %.
- Headcrabs (36) and bulls (24) after a player: never worse than with nodes.
- `regress.py --built script`: no differences.
- Time to make the file: 4 to 25 seconds in the background, 1.4 to 6 MB each.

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
  `work/maps/<map>/baked`; those there now fit the maps of 2026-12-25, 03:00. After changes of a map: again, or leave it to the game.
  `golive.py` takes it along, it copies the whole folder of a map.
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
