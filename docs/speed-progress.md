# Progress of the speed work

Branch `speed`, worktree `work/speed-src`. For whoever goes on: the task is in [parallel-work.md](parallel-work.md).

## Measured (3440x1440, Neon's settings, frames per second; "Neon" is what the report said while playing)

| Place | Neon | before, fresh map | now | processor now |
| --- | --- | --- | --- | --- |
| episode1 -11300 -9976 -800 | | 107 | 191 | 4.8 ms |
| episode1 -1302 6200 -40 | | 115 | 190 | |
| episode1_170704, under water | 131 | 126 | 180 to 188 | 3.1 to 3.9 ms |
| episode1_171122, 250 animated models in range | 96 | 73 | 74 to 76 | 12.7 ms, 3.3 of them only in the test (the player stands in something) |
| episode1_172517, rain | 53 | 89 | 121 to 127 (graphics card is the limit) | 4.5 to 5.5 ms |
| the same with the 64 corpses of the saved game | 53 | | 101 to 109 | 8.8 to 9.6 ms |
| episode3a, five reports | 111 to 144 | | 175 to 199 | 4.6 to 5.6 ms |
| episode3b, two reports | 88, 144 | | 174, 194 | 3.7 to 4.9 ms |

Walk through episode1, 40 seconds at 400 units a second with five saves: 162 frames per second, worst 1 % 15.1 ms, processor over 7 ms in 2 % of
the frames. Two frames over 30 ms: 50 ms by a scientist who looked for cover (repaired since, 15 ms), 33 ms at a jump of the test route into
another part of the map (9 ms sending, 17 drawing everything for the first time; also after a teleport or a level change in the game).
The runs after the last repairs (r6, r7) had somebody playing at the same time: the scientist and the saves are measured, the frame rate is not.
A place before and after the walk: the same speed. Time alone makes nothing slower, corpses do.

Visibility, 300 places in each map with other random numbers than those it learned from: 0 missing in all five and in the six small ones
(before: episode1 2, episode3a 20, finale 37 at only 60 places).

## Second round: the three places where Neon's processor choked (24 December, evening)

Measured with exactly the saved games of the reports (`work/reports-kept/2026-12-24-try/speed`), `bash work/speed-neon.sh <label>`.

| Place | Neon | before | now | worst 1 % | processor before | now |
| --- | --- | --- | --- | --- | --- | --- |
| 230115 | 97 | 101 | **184** | 15.8 to 6.9 ms | 9.5 ms | 3.3 ms |
| 230226 | 78 | 78 | **183** | 20.9 to 6.9 ms | 12.2 ms | 3.7 ms |
| 230300 | 47 | 75 | **181** | 24.2 to 7.0 ms | 12.5 ms | 4.3 ms |
| 171122, "250 models" (the same canyon) | 96 | 75 | **185** | | 12.7 ms | 5.2 ms |
| 172517 with the 64 corpses | 53 | 101 | **153** | | 9.3 ms | 4.7 ms |
| 172517, new game | 53 | 122 | **160** | | 4.5 ms | 4.5 ms |
| Walk through episode1, 40 s, five saves | | 162 | **196** | 15.1 to 7.0 ms | | |

The slowest single frame of that walk took 17.3 ms (before: 50), the ones with a saved game 9 to 11 ms.
At 172517 the weather is another one since the zones of `assets`: no rain. What the graphics card saves there is not to the credit of this work.

- **Cause 1, most of it:** small rooms, but 600 objects from everywhere were sent and drawn, among them 55 zombies up to 25,000 units away, awake and thinking. The void around
  the areas of a joined map counted as a room and "saw" half of the world; whoever stood near the border of a cube, or whose room was not found, got its view as well.
  Now the void is no room (`Mesh_FrontsAround`), and neighbouring cubes count only if one can look into them. Rooms seen from the place of 230300: 3468 before, about 30 now.
- **Cause 2:** all monsters thought in the same frame, ten times a second: 20 ms instead of 12. They are spread now, and look for others in a list of the living instead of all 8192 objects.
- Monsters that stand somewhere dry ask for water in every 16th frame. Ragdolls at rest in places without a connection to this one are not drawn.
- `vis_why [all | x y z]` says what is sent and why, `r_list` what drawing each object costs, `vis_check.py --why x,y,z` the same without a window.
- **`world.vis` has version 6 now.** The files for all eleven maps were in `work/speed-vis6`, better ones are in `work/speed-vis7` (third round); those in `work/speed-vis` are old and no longer valid.
  Tested from 300 to 500 new places in each map: 0 missing in all of them. Sent at each place in episode1: 66 objects instead of 122.
- Seen, not repaired: objects fall out of the world. In Neon's saved games three zombies and a leech, in episode2 right at the start a medkit and a dead scientist (both next to
  0 0 0) and a pushable box at 159 8269. They cost nothing any more, but they are missing somewhere. `vis_check.py` lists them ("LOST").
- Branch `assets` is merged into `speed` (sv_corpses, ragdolls at rest after 10 seconds, weather zones).

## Third round: "Too many geometry infos: the limit is 8192" (25 December)

**Cause:** nothing grows. For one frame, the whole map counted as visible. Each part of a monster with its own texture is a piece of geometry for the renderer: 27 for a zombie, 43 for a
barney. In Neon's saved game 282 pieces are drawn; with everything visible they are 9,299, and the renderer has room for 8,192. It took its lack of room for a fatal error.
Only episode1 (9,700 in the whole map) and episode2 (9,300) have that many; episode3a has 5,000, finale 2,700, episode3b 2,200.

**When everything counted as visible:** `world.vis` divides the map into cubes with rooms. In some cubes at the edge of the map the points inside and outside made one room, and when the first
three points were outside, all of it was thrown away. Whoever stood there was in no room, and got all objects. About 1 of 400 places on the normal way, so after some minutes somebody is there.
It is a mistake of my second round, and it cost speed at these places, too.

**Repaired:**

- Points are told apart one by one when `world.vis` is made (`Vis_FindRooms`), and a cube without a room uses the nearest rooms (`Vis_RoomsNear`). The second one works with the old files, too.
- The renderer leaves out what has no room and says so in one line; the same for vertices, indices and texture coordinates (`VertexCollector::WhatIsFull`). It checks before it changes anything: before,
  the counters went on counting. The map and the moving things have own buffers, so each of them may have 8,192 now, not both together.
- The buffer for the indices of the last frame was smaller than what a frame may have (2 of 9 million). More would have been written past its end. It has room for 6 million now, and that is the limit.
- `gl_budget.c`: a frame that wants more than three quarters of the room does not get the pieces that look smallest from the eyes. Hands, player and map always stay.
- A full texture table of ref_gl (8,192) takes the last place again, instead of an error.
- `vis_check.py` has living monsters now (a server without a window leaves them out), and says at which place most pieces are sent ("MOST") and where everything is ("BLIND").

**To see it coming:** `r_pieces` lists what the pieces of a frame belong to, `r_cpu_profile 1` has "pieces", "pieces left out", "piece verts", `frame_log` has the pieces of every frame,
`r_pieces_max 1200` tries out what happens when there is little room.

| Pieces of geometry drawn (room for 8,192) | before | now |
| --- | --- | --- |
| Neon's saved game | 282 | 293 |
| a place without a room, episode1 | 9,299: the crash | gone; no such place among 7,500 |
| -9249 -6223 -1141 in episode1, the fullest place found before | 2,119 | 213 |
| the fullest of 1,500 places: episode1, episode2, episode3a, episode3b, finale (counted by the server) | | 1,056, 873, 692, 418, 1,081 |
| the fullest of episode1 / episode2 / finale with killed zombies and all zombies burning | | 1,470 / 1,469 / 783 |
| the most ever seen, 64 burning zombies in one cave | | 1,771 |
| everything visible by force (`sv_novis 1`) | crash | 6,000 drawn, 3,400 small ones left out, no difference in the picture |

Speed in Neon's three saved games: 199, 190 and 178 frames per second (second round: 184, 183, 181). Walk through episode1: 192, one frame of 20 ms (a sound that was loaded).
Regression tests `world` (6 maps) and `play` (3 maps): no differences. Something visible was missing at 3 of 7,500 places.

**Files:** `world.vis` for all eleven maps, still version 6, in `work/speed-vis7`. The old ones go on working, but some cubes have no room in them. `vis_check.py --bake` makes them for a changed map.

## Distance cutoff, a fallback (25 December)

Whatever the visibility says, beyond **`rt_draw_distance`** (8000 units, 0 = off) only the map is drawn. **`rt_light_distance`** (12000, 0 = off): lamps fade out from there to half as much more.
Both in F10, "Rendering / Distance", saved like the other `rt_` settings.

| What | Where it is decided |
| --- | --- |
| monsters, items, models, sprites, beams, trunk boxes | server, `sdk/dlls/draw_distance.cpp`, called by `AddToFullPack`: not sent. From the eyes, or from the camera of a scene, to the box |
| corpses, loose physics objects, thrown grenades | sent, but not drawn: `ref/gl/gl_distance.c`. Their physics is in the renderer; without them being sent it would begin again when one comes back |
| temporary entities, particles, tracers, beams of the client, flames | `gl_distance.c`, not drawn; flames get smaller first |
| lamps | `LightManager::Add` asks `RT_LightMatters`, which gives a share now instead of yes or no |
| always there | map, doors, trains and everything else of the map, `env_sky`, players, `cine_actor`, monsters in a scripted sequence, what hangs on one of them (`MOVETYPE_FOLLOW`) |

- What is larger than 128 units is seen from as much farther away: a thing of 512 units up to 32,000. Things that were left out come back at 95 % of the distance. Sprites and beams fade from 85 % on.
  Models have no fade: a half transparent model would need another way of drawing. A zombie at 8,000 units is about 15 pixels high.
- Lamps: the largest areas are 10,000 units from corner to corner, so nothing one can see gets darker with 12,000. Only with a finished lightmap, not while one is baked; the sun and the lamps with
  visible beams are not touched.
- Monsters think as before: nothing in the game asks what was sent. Sounds and saved games do not depend on it either; a demo has what was sent.

| `work/speed-try`, 3440x1440, Neon's saved game | without | with 8000 |
| --- | --- | --- |
| pieces, normal | 295 | 295 |
| frames per second, normal | 171 | 170 |
| pieces, everything visible by force (`sv_novis 1`) | 9,683 wanted, `gl_budget.c` has to leave some out | about 4,300 to 4,800, nothing left out |
| frames per second, everything visible | 32 | 48 |

24 places in episode1, episode2 and finale (some of them inside, three of episode2 behind its title): no object missing in the pictures; what differs is the colour of the sky, which goes on changing after
a jump with or without the cutoff. In episode1 it leaves out up to 59 of 180 pieces that the visibility sends for nothing. Nine corpses, cut off and back: they lie as before. `regress.py play`: 58 maps, no
differences. **Not tried:** a scene with its own camera, the ride and the steamer with it, the fade of sprites, the settings in the F10 window.

**For the merge:** `PFN_rgLightMatters` in `RTGL1.h` returns a float now, so `ref_gl` and `RayTracedGL1` only work together, and the game DLL belongs to them (without it only the renderer's half works; without
the renderer's setting the game DLL sends everything). Trees that are objects (`th_tree`): the box of the trunk is not sent beyond the distance, that is far from any movement prediction. If the renderer draws
trees from its own list they stay visible.

## Done

- `frame_log`, `tools/profile/play.py`: what every single frame spends its time on, places, a route, saved games of reports.
- No sleep before a frame that is due (1.5 ms in each frame), list of the water objects on the server, faster box and point tests.
- Rain shader leaves empty cells early (3.3 to 1.7 ms), same picture.
- Water of `.glb` maps: disappeared because its height was compared in two different coordinate systems, and from below because
  only one side was drawn. Now one piece for each texture, turned to the viewer.
- Visibility: finer borders, learns from 40,000 places of the player, hidden objects are looked for again in the game.
  `tools/vis_check.py` tests it and makes it (`--bake`).
- Models at rest keep their finished vertices (`gl_still.c`), every corner of a mesh is sent once instead of once for each triangle strip.
- Saved games: 26 ms, sometimes 150 because of the disk. Now 5 to 15 ms and the disk does not matter: no clearing of 64 MB twice, tables instead
  of searches for objects and functions, no empty screenshot of the whole screen, and a thread writes the files (`sv_savewrite.c`).
  Everything that reads, lists or deletes saved games calls `SaveFile_Finish` first.
- Monsters: walking around obstacles was tried for each node that could be cover, 41 ms for one scientist. At most 300 trial steps in one thought,
  then the node graph as before (`TRIANGULATE_STEPS` in `monsters.cpp`).
- Path search: `BuildNearestRoute` asks for the distance before the way. The renderer asked the disk for `weather.json` in every frame, now twice a second.
- Sounds of thunder are loaded with the map.

## Not reached

- 144 frames per second are reached at every measured place of episode1. The graphics card is the limit now, 5.2 to 6.4 ms.
- Not measured since the second round: speed in episode2, episode3a, episode3b and the finale. They have the same repairs and more hidden objects than before.
- Whether fights feel the same after the changes for monsters: play it. Monsters that cannot be seen sleep now as they did in the original maps; before, many far away were awake by mistake.
- Grass is already around the player. Its cost is 0.1 ms, and up to 0.8 ms for the wind.

## Try it

`work/speed-try/StartGame.cmd`: all eleven big and small maps with this code. New game, save, load and the change to episode2 were tested.

## To merge

- **`world.vis` has a new format (version 6): make it again for all big maps**, or copy the ones in `work/speed-vis7` if the map has not
  changed (`<map>.vis` is `maps/<map>/world.vis`; it is thrown away by itself if the triangles are others). `python tools/vis_check.py --bake [map]`,
  three to seven minutes for each map, no window. Without it the game makes one in the background at the first start, but without learning.
- **Baked light stays as it is.** Format of the lightmaps not touched.
- Engine, `ref_gl`, renderer with its shaders and the game DLL belong together, deploy all four.

| Old file | Why |
| --- | --- |
| `engine/common/host.c` | no sleep before a late frame; hooks of the frame log |
| `engine/server/sv_main.c`, `sv_phys.c`, `client/cl_main.c`, `cl_view.c`, `s_load.c`, `common/model.c`, `cmd.c` | hooks of the frame log, one or two lines each |
| `engine/server/sv_world.c`, `common/world.h` | list of water objects, finer tree of areas for `.glb` maps |
| `engine/server/sv_save.c`, `sv_cmds.c`, `client/cl_report.c`, `client/cl_scrn.c`, `common/imagelib/img_bmp.c`, `client/ref_common.[ch]`, `common/ragdoll_bridge.h`, `ref/gl/gl_ragdoll.c` (only `Ragdoll_Save`, now `Ragdoll_SaveTo`), `platform/win32/lib_win.c`, `sdk/dlls/util.cpp` | saving |
| `engine/common/mesh_trace.c` | larger cache, faster box test |
| `engine/common/mesh_vis.[ch]`, `mesh_trace.[ch]`, `server/sv_vischeck.c` | visibility |
| `engine/server/sv_phys.c`, `sv_frame.c` | dry monsters at rest; notes for the frame log |
| `ref/gl/gl_rmain.c`, `gl_context.c`, `gl_local.h` | `r_list` |
| `engine/common/mod_skel.c` | looks for changed models less often while the game has been in front for 20 seconds |
| `ref/gl/gl_rsurf.c`, `gl_warp.c` | water of `.glb` maps |
| `ref/gl/gl_studio.c` | the drawing of the meshes and `gl_still.c` |
| `ref/gl/gl_backend.c` | no empty screenshot with a saved game |
| `ref/gl/ragdoll_physics.cpp` | brushes in a table instead of a search |
| `ref/gl/gl_rmain.c`, `gl_rmisc.c` | `@seconds` in test scripts; forgets kept models with the map |
| `rtgl1` `VulkanDevice.cpp`, `EfRain.comp`, `ASManager.cpp`, `FolderObserver` | `weather.json`, rain leaves early, grass around the player and changed files without hitches |
| `sdk/dlls/world.cpp`, `regress.cpp`, `monsters.cpp`, `util.[ch]` | thunder; `test_route`; path search, thinking spread over frames, list of the living |
| `rtgl1` `RTGL1.h`, `RTGL1.cpp`, `VulkanDevice.[ch]`, `ASManager.[ch]`, `VertexCollector.[ch]` | third round: nothing fatal when a buffer is full, `rgUtilGetGeometryCounts` (new function: ref_gl needs this renderer) |
| `ref/gl/gl_opengl.c`, `gl_rmain.c`, `gl_context.c`, `gl_wounds.[ch]`, `gl_image.c`, `ref_gl.vcxproj` | third round: hooks of `gl_budget.c`, counters, full texture table |
| `sdk/dlls/client.cpp`, `CMakeLists.txt`; `ref/gl/gl_studio.c`, `gl_sprite.c`, `gl_beams.c`, `gl_rpart.c`, `gl_fire.c`, `gl_rlight.c`, `gl_opengl.c`, `gl_rt_cvars.h`, `ref_gl.vcxproj`; `rtgl1` `RTGL1.h`, `LightManager.cpp` | distance cutoff: hooks of `draw_distance.cpp` and `gl_distance.c`, two settings |
| `tools/mega.py`, `worlds.py` | `MEGA_VIS`; `--play NAME` |
