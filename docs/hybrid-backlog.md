# Hybrid renderer backlog

Items deferred for later passes. Newest at the bottom of each section.

## Performance (larger optimization pass)

- **Dynamic geometry upload on monster-heavy spots** (2026-12-13). On they18 (fire room
  `-776.9 3411.6 208.1`, blue room `-1978.8 2049.8 1432.1`) the `scene_dyn` stage costs about
  0.85 ms against about 0.28 ms on other maps, with or without `sv_novis`. Likely zombies,
  corpses and ragdolls rebuilt as dynamic geometry every frame. Check what is uploaded per
  frame (counts per entity type), whether static brush entities (func_wall, func_illusionary)
  can move to the static scene, and whether skinned models can skip BLAS rebuilds when
  their pose hasn't changed.
- **World light-culling grid** (tried 2026-12-13, reverted). A per-cell light list made the
  direct pass ~1.5 ms slower from shader overhead despite cutting lights per pixel. The
  per-light reach test (`HYBRID_CULL_FLOOR`, data_2.w) replaced it. A compute pre-pass that
  builds per-tile light lists might still win on maps with hundreds of lights.

## Known issues

- they18 node graph rebuilt and failed in a play session (bad node near the campfire room);
  bench loads the existing `.nod` fine. Needs `-log` from a session where it happens.
