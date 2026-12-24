# Progress of the speed work

Branch `speed`, worktree `work/speed-src`. For whoever goes on: the task is in [parallel-work.md](parallel-work.md).

## Measured (3440x1440, Neon's settings, frames per second; "Neon" is what the report said while playing)

| Place | Neon | before, fresh map | now | processor now |
| --- | --- | --- | --- | --- |
| episode1 -11300 -9976 -800 | | 107 | 179 | 5.4 ms |
| episode1_170704, under water | 131 | 126 | 188 | 3.9 ms |
| episode1_171122 | 96 | 73 | not measured again | |
| episode1_172517, rain | 53 | 89 | 127 (graphics card is the limit) | 5.5 ms |
| the same with the 64 corpses of the saved game | 53 | | 72, while other programs were running | 13.3 ms, 8.7 of it drawing models |
| episode3a, five reports | 111 to 144 | | 175 to 199 | 4.6 to 5.6 ms |
| episode3b, two reports | 88, 144 | | 174, 194 | 3.7 to 4.9 ms |

Visibility, 300 places in each map with other random numbers than those it learned from: 0 missing in all five
(before: episode1 2, episode3a 20, finale 37 at only 60 places).

## Done

- `frame_log`, `tools/profile/play.py`: what every single frame spends its time on, places, a route, saved games of reports.
- No sleep before a frame that is due (1.5 ms in each frame), list of the water objects on the server, faster box and point tests.
- Rain shader leaves empty cells early (3.3 to 1.7 ms), same picture.
- Water of `.glb` maps: disappeared because its height was compared in two different coordinate systems, and from below because
  only one side was drawn. Now one piece for each texture, turned to the viewer.
- Visibility: finer borders, learns from 40,000 places of the player, hidden objects are looked for again in the game.
  `tools/vis_check.py` tests it and makes it (`--bake`).
- Saving: no more clearing of 64 MB twice, no empty screenshot of the whole screen. Not measured yet.
- Models at rest keep their finished vertices (`gl_still.c`), every corner of a mesh is sent once instead of once for each triangle strip.
- Saved games: objects and functions were found by going through whole lists, for each object. Tables now.
- Sounds of thunder are loaded with the map.

## To merge

- **`world.vis` has a new format (version 5): make it again for all big maps**, or copy the ones in `work/speed-vis` if the map has not
  changed (`<map>.vis` is `maps/<map>/world.vis`; it is thrown away by itself if the triangles are others). `python tools/vis_check.py --bake [map]`,
  three to seven minutes for each map, no window. Without it the game makes one in the background at the first start, but without learning.
- **Baked light stays as it is.** Format of the lightmaps not touched.
- Engine, `ref_gl`, renderer with its shaders and the game DLL belong together, deploy all four.

| Old file | Why |
| --- | --- |
| `engine/common/host.c` | no sleep before a late frame; hooks of the frame log |
| `engine/server/sv_main.c`, `sv_phys.c`, `client/cl_main.c`, `cl_view.c`, `s_load.c`, `common/model.c`, `cmd.c` | hooks of the frame log, one or two lines each |
| `engine/server/sv_world.c`, `common/world.h` | list of water objects, finer tree of areas for `.glb` maps |
| `engine/server/sv_save.c`, `platform/win32/lib_win.c`, `sdk/dlls/util.cpp` | saving |
| `engine/common/mesh_trace.c` | larger cache, faster box test |
| `engine/common/mesh_vis.[ch]` | visibility |
| `engine/common/mod_skel.c` | looks for changed models less often while the game has been in front for 20 seconds |
| `ref/gl/gl_rsurf.c`, `gl_warp.c` | water of `.glb` maps |
| `ref/gl/gl_studio.c` | the drawing of the meshes and `gl_still.c` |
| `ref/gl/gl_backend.c` | no empty screenshot with a saved game |
| `ref/gl/ragdoll_physics.cpp` | brushes in a table instead of a search |
| `ref/gl/gl_rmain.c`, `gl_rmisc.c` | `@seconds` in test scripts; forgets kept models with the map |
| `rtgl1` `EfRain.comp`, `ASManager.cpp`, `FolderObserver` | rain leaves early, grass around the player and changed files without hitches |
| `sdk/dlls/world.cpp`, `regress.cpp` | thunder; `test_route` |
| `tools/mega.py`, `worlds.py` | `MEGA_VIS`; `--play NAME` |
