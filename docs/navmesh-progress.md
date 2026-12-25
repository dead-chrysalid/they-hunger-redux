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

**Where it plugs in**

- Engine, `common/nav_build.c`: makes `world.nav` next to `world.vis`, in background threads, thrown away when triangles or objects changed.
- Game code, `sdk/dlls/navmesh.cpp`: loads it, finds ways, doors, drawing. `BuildRoute` asks it first; the straight line, walking around things
  and the nodes stay as they were for everything the navmesh cannot answer, and for `.bsp` maps. Hiding (`FindCover`, `BuildNearestRoute`)
  takes places of the navmesh where no nodes are near.
- Sizes: 24 (headcrab, chicken, hand), 32 (people, zombies, houndeyes), 64 (alien grunts, bullsquids, bulls). A map from Blender collides with the exact size
  of the monster, there are no hulls of fixed sizes any more.

## State

1. Read, decided (this file).

## Next

Slope fault, test command, builder, search, objects, drawing, measuring.
