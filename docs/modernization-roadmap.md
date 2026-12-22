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
| 5 | Mesh map prototype: one room, and a large world | |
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

The step that decides whether the rest is worth it. One room with stairs, a
slope, a ladder, water, a door and a monster, made in Blender.

- **Collision** goes behind one interface. The engine already has a hook for it
  (`ClipMoveToEntity` for `SOLID_CUSTOM`). Bullet is already in the engine for
  ragdolls: try it first. Use Jolt only if it replaces Bullet completely.
- **Feel**: put the recorded collision queries of the original maps to the new
  code, and compare the walks of the `play` check.
- **Inside and outside**: a triangle mesh does not know what is solid. Water,
  ladders, sky and solid areas need their own volumes.
- **Visibility** also decides when monsters wake up. Distance alone would wake
  them through walls: use rooms and portals.
- **Other users of the BSP**: rain, rain sound, ragdolls, decals, footstep materials.

#### Large worlds

Xash can load worlds larger than 4096 units from the centre, and has a switch
for it (`ENGINE_WRITE_LARGE_COORD`), but this game does not turn it on. The
switch alone is not enough:

| Limit today | Where |
| --- | --- |
| Effects: ±4096. With the switch ±32768, but rounded to whole units | `MSG_WriteCoord` in the engine, `READ_COORD` in `cl_dll/parsemsg.cpp`, which ignores the switch |
| Monsters, other entities, events and the player as others see them: ±4096 | `delta.lst` |
| The player's own position, beams: ±8192 | `delta.lst` |
| Thrown and flying things count as outside the world past ±4096 | `CBaseEntity::IsInWorld`, and copies in `apache`, `controller` and `nihilanth` |
| Bullets and sight lines end after 4096 or 8192 units | Trace lengths across the SDK |
| View distance of 4096 | `sv_zmax` |

The game only talks to itself, so saving bandwidth is pointless: send positions
as full floats and keep the world size in one constant. This can be done and
tested on the existing maps, before any mesh map exists.

### 6. Mesh maps

`maps/<name>/world.glb` and `entities.json`; a converter from `.bsp`; doors and
trains as named nodes; triggers and water as simple volumes. Navigation with
Recast and Detour, first tried on existing maps, where 2,700 hand-placed nodes
allow a comparison.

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
