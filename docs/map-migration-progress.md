# Progress of the map migration

For whoever goes on: read [the plan](map-migration-plan.md), then this. Newest state on top. Neon said "start" on 2026-12-24 at 02:00.

| Step | State |
| --- | --- |
| 1 Valley (`they2` to `they5`) into the live game | done 02:27, previous files in `work/editor/before-deploy-2026-12-24` |
| 2 General joining tools, object limit | done: `tools/mega.py`, [guide](mega-maps.md); 8192 objects |
| 3 Bug reports with `T` | done, `tools/reports.py` reads them |
| 4 Trial: E (`they48` to `they53`) | joined, `check` ALL GOOD without workarounds. Pictures of all areas compared, level changes to and from it tested. Playable copy `work/finale-try` starts, enemies attack. Open: the long scenes (train to its end, helicopter, lift), and Neon plays it |
| 5 A, B, C, D | `episode1`, `episode3a`, `episode3b` joined and checked. An agent works on `episode2`. Build nothing in this worktree while they run: their tests use its programs |
| 6 Single maps | converted as `they15x`, `they30x`, `they42x`, `they54x`, `they55x`, `they56x` in `work/maps`, compared by pictures. Scenes not played yet |
| 7 Speed, loading in parts, whole game tested | open. Known: **grass** (450,000 blades for all maps together, so a mega map has much thinner grass than its originals: `they33` alone has 448,000; load it around the player), background conifers as instances (2.9 million vertices in `episode3a`), `world.vis` has to be delivered with each map (a minute or two of work on the first start), turning things test every object of the map each frame (`SV_PushRotate`) |
| Asset browser | finished by an agent, merged into `ride` 03:50. Library in the content repository, `HungerRedux/assets`. All seven checks without differences on the merged build (03:54). Ready for the live game, waits for Neon's yes: engine, `ref_gl`, `RayTracedGL1`, server DLL together, and `HungerRedux/assets` |
| After the migration, in the order of the plan | **on hold, do not start**: Neon decides when (2026-12-24 afternoon). Neon also does the playtesting; automatic checks stay ours |

## Where things are

- Projects and their scripts: private content repository, `.workspace/mapsrc` (`valley-channel.blend`, `join/`).
- Try-out copy of the valley: `work/valley-try`. Live game: `work/editor`, its code is on the branch `editor` and belongs to the editor session.
- Code of this work: branch `ride`, worktree `work/mesh-maps-src`. Deployed on 2026-12-24 02:27; the branch `editor` was fast-forwarded to it, the editor session was idle.
- Backup: `python tools/backup.py E:/TheyHungerRedux-backup`.

## Log

- 2026-12-24 02:00 Started. Corridor corner of `they5` above the tunnel angled in `join/polish2.py`, `tools/map_overlap.py` written.

- 02:15 `maps/worlds.txt` (game DLL, `worlds.cpp`) sends level changes to an original map to the mega map that has it now. Saved games may have 64 MB.
- 02:15 `regress.py --built` tested the build of the editor worktree, never this one. Fixed; everything is tested again.

- 02:27 Deployed: programs, valley, key `T`, 8192 objects. All seven regression checks without differences before it. Neon's saves on the old valley and their own version of it (moved `they5`, tunnel with eight bends) are in the backup folder; `map.json` of it also in `mapsrc/valley/before-2026-12-24`.
- All tests share three places for windows with graphics (`regress.window`): six at once filled the graphics memory and made tests fail.
- `maps/worlds.txt` does not exist yet: a new game still plays the original maps. Switch it on when the whole game was tested.

- 03:28 `tools/worlds.py` written: level changes between original and big maps, saving and loading.
- 03:36 All seven regression checks without differences on the repaired renderer (finer baked light only for `.glb` maps: it had made the baked light of 25 original maps invalid). Not deployed yet.
- 03:20 Trial of the finale found: names of map textures depended on capitals (white windows in every `.glb` map), too many trees stopped big maps
  from loading, settings of single maps in `rt/data/scenes` got lost, baked light too coarse. All repaired in the renderer and `mega.py`.
  My build script is now in the scratchpad under `main/`, the asset agent uses its own folder.

- 03:40 `tools/worlds.py`: 17 level changes between original maps and valley, finale, `they30x`, `they42x`, `they54x` arrive in the right place, saves load.
  Three never worked in the original (`they1` onroad and onrail, `they55` back to `they54`): nobody gets there.

- 04:00 Next: after 06:00 start three agents (A `episode1`, B `episode2`, C `episode3a`), then D `episode3b`. The briefs are in `docs/mega-briefs.md`, the starting layouts
  in the content repository (05:00, crossings checked with `gates`).

- 07:30 Limits found by the full maps and raised: shapes 976 to 3,300, seen at once 2,048 to 4,096, messages, geometry pieces to 8,192,
  static vertices to 6.3 million. An error window of the renderer ("has just stopped moving") is gone. Until the sight is known only near things are shown.
  Tests ran at 7 pictures a second since 03:30, because the screen went off: `RTGL1_PRESENT_EVERY` in `regress.py`. My laboratory is `work/assets-src`,
  agents test with this worktree.

- 08:25 Regression checks of the limits clean (all seven). Found by the agents and repaired on `ride`: ladders of joined maps could not be climbed
  (also in the live valley: three of them), models after number 1,024 looked like others, beams on objects after 4,095, removed forest trees came back,
  trees of maps without a trees file had no solid trunk. `mega.py ladders`, part of `check`. Checks of this version run (`work/rm1.log` to `rm3.log`).
  Next, while the agents work: pictures and scenes of the single maps, long scenes of the finale; then grass around the player.

- 09:45 (the clock of the PC jumped one hour at 09:33) Usage limit reached, resets 11:40. New in `work/assets-src` (branch `assets`, committed, NOT yet in
  `ride`): `tools/scenes_test.py NAME`: touches every trigger and button without a window, original against joined map, 1 to 5 minutes a map. Finale 98 of 98
  the same. And in `bsp-to-glb.py`: calls for a name that the map itself does not have no longer reach a neighbour that has it.
  Results: valley 137 of 143 (4 only because of the clock), episode3a 226 of 239: `spider_mm1/2` and `kill_spidy_web1/2` fire in the joined map only (they31, they32),
  they32:9 `intake_barrier` lacks the generator scene. episode1: `scenes.txt` in `work/maps/episode1`.
  Next: 1. `work/rm3.log` (walk through the 58 maps with the build of mesh-maps-src); 2. merge `assets` into `ride`, build client server ref xash;
  3. tell the three agents to use scenes_test.py (if they stopped at the limit: continue them with a message); 4. grass around the player.
  they55/they56: pictures fine (they55 darker on the ground only because the original has no baked light).

- All seven regression checks of the build in mesh-maps-src (ladders, model numbers, trees) are clean. Scene test of episode1 done, results in
  `work/maps/episode1/scenes.txt`. Usage limit reached, resets 11:40: go on with the list "Next" above, from 2.

- 11:45 The disk had been full since 09:50: 302 old test folders deleted (links first), 99 GB free. `mega.py` tidies up by itself now and stops below 15 GB.
  `assets` is merged into `ride` and built in this worktree: scene test, own names for calls a map can't answer. The three agents go on with it.
- 12:05 Regression checks of that build: script, world, convert, blender clean; `they5` differs by hundredths of a unit; three test rooms (`regress-room`,
  `regress-room-far`, `edit things`) hung for 61 to 81 s because nine games with a core each ran beside them. Scene tests share four places now. The rooms are repeated.
- 12:15 In `work/assets-src` (committed, not in `ride` yet): maps joined from several keep all their grass (episode3a 2.6 million blades instead of 450,000);
  what is near the camera is shown (`ASManager::StreamGrass`). Moving doors ask first who is near (`sv_phys.c`). Pictures of they33 equal the original.
  Its regression checks run (`work/rm1.log` to `rm3.log`). Then: merge into `ride`, build here when no agent tests.

- 12:25 All seven checks of the grass version clean, merged into `ride`, built here. Agent D (`episode3b`) started. New: `mega.py bake NAME` (light and visibility before
  `play`, tests use it too), `worlds.py --play` (`work/whole-try`: all big maps, a new game goes through them). T inside F10 and `bug_goto` tested. Scenes of the six
  single maps: all as in the originals. Finale: playable copy renewed.
- they14, 15, 17, 19, 20, 34, 36, 41, 42 and 44 to 56 have no baked light in the original: rooms without lamps are brighter there than in the big maps.
- 14:10 Speed: moving parts are handed over ready-made (`RT_DrawKept`), lamps, water tests and texture settings are remembered, trees sway in our own
  memory. The same 16 places in `episode1` and `episode3a`: 8 to 15 ms before, 6 to 10 ms after (the dive: 35 to 16, over 100 models in view).
  Tool for the next time: `tools/profile` shows in which function the game spends its time.
- 14:10 Sky and barriers of one map stood in the way in another (30 places in `episode3a`, 4 in `episode1`): `build` opens them, `check` finds them.
- 14:10 Monsters that stand a little in the ground step out. All seven checks without differences.
- 14:10 Being made again with all this: light, checks and playable copies of `episode3a`, `finale`, `episode1`, `episode3b` (`work/final-*.log`).

## Questions for Neon

- May the asset browser and the repairs of today go into the live game?
- `episode3a`: the dive from `they39` to `they40` is about 400 units shorter; from the roof in `they40` rocks and treetops of other areas can be seen.
- `episode1`: the tunnel between `they5` and `they6` has another shape, as long as before. One steamer goes the whole way. One sun for all: `they7` to `they14` had a higher one.

- Finale: the brick tunnel between `they48` and `they49` is 1024 units longer (4 s of walking), because the two yards were in one place.
- Finale: shooting the lamp `outbulb7` in `they48` also switches the lamps of that tunnel, as in the original. Left as it is.
- Finale: the door frames of `they50` glowed a little, those of the next maps never did. Off everywhere now.
- 24 Dec 16:45: Neon wants fewer tests ("getting out of hand"): one short check per finished map, no repeated picture comparisons, no re-runs of what passed. The hourly wake-up is deleted at their wish.
- The light runs of episode3a and episode1 crashed at 14:06 because three big windows filled the graphics memory. `mega.py bake` now takes two places and only one bake runs at a time.
- Agent B stopped at the usage limit; episode2 was built and its walks done. The main session finishes it: light, one check.
- Left for later, untested: under water it is too bright in they5, they10, they11 (rain and fog go on below the surface). A first change lies in the content repository, `.workspace/mapsrc/water-rain.patch`.
- 24 Dec 17:05: all maps built, light and visibility done. Episode two: 38 of 38 walks, 16 of 16 ladders, 3 small holes left (not compared with the originals). Level changes between all big maps and saves right (three ways back lead into the void, as in the originals).
- `work/whole-try/StartGame.cmd`: the whole game with all joined maps, handed to Neon for playing. Not in the live game. Next: Neon's findings (T key), then the live game after their yes. The wishes stay on hold.
