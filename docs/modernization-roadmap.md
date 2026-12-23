# Modernization roadmap

The goal is a modern base for making new content without GoldSrc's tools and
limits. Stitching the original maps together and expanding them is a main use,
so large worlds are a requirement, not an extra.

Original plan by Neon, December 2026. Revised after a review of the code.

## Rules

1. The game stays playable after every step. `tools/regress.py` has to pass.
2. Old content keeps working: `.bsp`, `.mdl`, entity chains, node graphs, `.wav`.
   It is converted map by map, only when a map is being expanded.
3. Player movement (`pm_shared`), weapon feel and the `CBaseMonster` combat loop
   are not rewritten. Only what they ask questions of may change.
4. Blender makes geometry. The LiveEditor places entities, lights and triggers.
5. New formats are plain text or standard files, with hot reload and a debug view.

## Order

| Step | Contents | State |
| --- | --- | --- |
| 1 | Backup, regression tests, tagged baseline | Done |
| 2 | One repository for the code | Done, except the release pipeline |
| 3 | Finish the `.glb` character tools | Done |
| 4 | Lua scripting, on the existing maps | Done |
| 5 | Mesh map prototype: one room, and a large world | Done |
| 6 | Mesh maps, map converter, navigation mesh | Depends on 5 |
| 7 | Sound, effects | Any time after 2 |
| 8 | New user interface | Only if the current one gets in the way |

### 1. Safety net

- `tools/backup.py` writes all repositories and large files to a drive.
- `tools/regress.py` checks every map, see [regression tests](regression-tests.md).
- Merge the active branches into `master` and tag that state.

### 2. One repository

`engine/`, `sdk/`, `rtgl1/`, `mainui/`, `shared/`, `tools/` and `docs/`, with
their git history. Content stays in its own private repository.

- Worktrees stay: they are how two features are developed side by side.
- `shared/` starts with our own headers, `skel.h` first. The engine and SDK
  copies of the old common headers differ and are merged one at a time, if ever.
- The components keep their licences. Shared headers need one that suits both
  the GPL engine and the Valve SDK code.

One commit can change engine, SDK and renderer, and `tools/Feature.ps1 build`
builds and deploys them. See [monorepo.md](monorepo.md). Still to do: convert or
retire the release pipeline (`tools/StillHunger.*`, `project.json`).

### 3. Characters

Done. Four-bone skinning, cross-fades, layers, events, hitboxes and springs were
there; added were a readable `.anim.json` beside the model, animations shared
between models, reloading while the game runs, a joint and hitbox view, and an
in-game viewer for any file. A plain creature exported from Blender 5.2 with the
default options works, also with a scaled armature.

The workflow is in `engine/Documentation/skeletal-animation.md`.

### 4. Lua

Done, see [lua-scripting.md](lua-scripting.md). Lua 5.4 in the server DLL,
`maps/<name>/script.lua`, stages that can wait, and calls in both directions
between Lua and entities.

The plan was that a stage starts again from its top after loading, because
coroutines cannot be saved. It turned out better: the runtime notes what a stage
did and was told, repeats that without effect after loading, and goes on at the
exact `wait` where the game was saved.

### 5. Mesh map prototype

Done, see [mesh-maps.md](mesh-maps.md). `maps/<name>/world.glb` is exported from
Blender and played without a compiler. The room with stairs, slopes, a ladder,
water, a door and a zombie works, ray traced with Blender's own lights.

- **How**: the `.glb` becomes a BSP2 file in memory with a single leaf, so all
  code that reads maps goes on working. Only collision is new. Bullet was not
  needed: our own triangle tree gives the same answers as the old one.
- **Feel**: the recorded collision queries of all 58 original maps were put to
  the new code. For things of the player's size about 80% of the answers are the
  same, and 90% of the distances differ by less than 0.7 units. Of the walks in
  the `play` check 31 of 58 end in the same place at every step; most others are
  about 4 units off, where the path runs exactly along an edge. A few drift
  further apart. How it feels to a player has to be tried.
- **Large worlds**: positions are sent as floats, and the limit is 131072 units
  instead of 4096, in one constant (`shared/world_size.h`). It holds for `.bsp`
  maps, too. The test room works the same 20,000 units away from the centre.
- **Visibility** works itself out in the background. The speed of large maps is done: 393,160 triangles run as fast as 19,180.
  The [converter](converting-maps.md) for the original maps is done, too, and it
  joins neighbouring maps into one level.
- **Joining for good** is done by hand in Blender: `tools/blender_map.py` makes a project of complete, movable maps and plays
  it, see [joining maps](joining-maps.md). Order agreed with Neon: connect the maps, then repair the scripts, then details.
  Moving, connecting and closing holes is quicker in the game: the [map editor](map-editor.md) in F10, first version.
  Streaming and more speed come after the first big map exists. Original scenes go to Lua when a map needs it, not before.

### 6. Mesh maps

`maps/<name>/world.glb` and `entities.json`; a converter from `.bsp`; doors and
trains as named nodes; triggers and water as simple volumes. Navigation with
Recast and Detour, first tried on existing maps, where 2,700 hand-placed nodes
allow a comparison.

- **First: keep the map on the graphics card.** Every triangle is sent in every
  frame now, which costs 17 ms for 100,000 of them. Without this, stitching maps
  makes no sense.
- **Rooms and portals** decide what is seen and which monsters wake up. Distance
  alone would wake them through walls.

Done when two or three converted neighbouring maps run as one level.

### 7. Sound and effects

- **Sound**: OpenAL Soft, for its headphone positioning, reverb and muffling
  filters. miniaudio has none of these built in. Sentences and lip movement have
  to keep working. The mixer today already runs at 44.1 kHz and plays MP3.
- **Effects**: move the settings of the existing particles (`cl_dll/weapon_fx.cpp`)
  into JSON with hot reload, then let animation events and Lua start them.

### 8. User interface

The HUD, inventory and menus were redone in December 2026. Notes and journals
can be added to them. Replace them only when they really block something.
