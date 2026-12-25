# Four people at the same time, started 2026-12-24

Neon gave the go on 2026-12-24 in the evening and wants it done in parallel; conflicts are solved when it is merged. One session
coordinates ("the coordinator", works in `work/assets-src`): it puts the current state into the live game, does the weather zones and the
ragdoll cleanup, merges, bakes and hands over. Everybody else has one task, one branch and one folder with code:

| Task | Code (branch) | Map source | Playable result |
| --- | --- | --- | --- |
| Speed and visibility | `work/speed-src` (`speed`) | none | numbers, and `work/speed-try` |
| New beginning | `work/beginning-src` (`beginning`) | `mapsrc/ep1start` | `work/beginning-try` |
| Swamp | `work/swamp-src` (`swamp`) | `mapsrc/ep1swamp` | `work/swamp-try` |
| Fire and molotov | `work/fire-src` (`fire`) | `mapsrc/firetest` or a small room from a script | `work/fire-try` |

Paths: the repository is `D:/Modding/theyhunger/They Hunger Redux/they-hunger-redux` ("ROOT"). `work/` and `repos/content` are in there.

## Read first

`AGENTS.md` of ROOT/.., this file, your task in [map-migration-plan.md](map-migration-plan.md) (section "After the migration"), and what
fits: [mega-maps.md](mega-maps.md), [mesh-maps.md](mesh-maps.md), [scenes.md](scenes.md), [lua-scripting.md](lua-scripting.md),
[converting-maps.md](converting-maps.md), `mapsrc/episode1/notes.md` in the content repository.

## Rules for all

- **Own folders only.** Write in your code folder, your `mapsrc/<name>`, `work/maps/<name>`, your `-try` folder and test folders with your name
  in them. Not in: other people's folders, `work/editor` (the live game), `work/lighting` (its files), `work/whole-try`, `work/ride`,
  `mapsrc/episode1` and the other finished maps, `work/active-feature.json`, `D:/Games`, the legacy folder. Game folders are full of links to the real files:
  look with `R.is_link`, never delete one with `rm -rf`, use `mega.clear`.
- **Set `MEGA_CODE`** to your code folder for everything in `tools/`, so that your own build is tested.
- **Build** with `powershell -NoProfile -ExecutionPolicy Bypass -File tools/Feature.ps1 build -NoDeploy -Source work\<yours>-src [-Components ...]`. A new folder has to be built once
  completely. Never deploy, never `Feature.ps1 new/use/deploy`.
- **Shared things.** Three windows with graphics for everybody (`regress.window()` waits for a place) and one bake at a time. `mega.py` and `regress.py` do that by themselves; own test
  scripts must start the game with `regress.launch`/`started_in`, so that the window stays out of Neon's sight, mouse and keyboard. Neon uses the computer
  and may be playing: only stop programs that you started, by their process id.
- **Tests: few and short.** One check for each finished thing, no repeats of what passed, no long series of pictures. Neon plays it. Not the whole of `regress.py`: its test
  folders are shared; the coordinator runs it after merging. A single part (`regress.py --built script`) is fine when your change can break it.
- **Merge friendly.** New code in new files where it makes sense, small hooks in old ones, no reformatting, no renaming, no clean-up of what isn't yours. Say in your
  progress file which old files you changed and why. New fields of saved objects at the end.
- **Commit often** on your branch, with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>` at the end. Never push, never merge, no bare `git stash`.
- **Content** (maps, models, sounds, pictures, everything made from the mod's textures) never goes into the code repository, it is public. It goes into
  `repos/content` (private, one folder for all, branch as it is): commit only your own paths, `git add <paths>` and `git commit -m ... -- <paths>`; if `index.lock` is there, wait and
  try again. Never push it.
- **No downloads**, no accounts, nothing published. Make sounds and models yourself (`tools/scenes/kit.py`, `sounds.py`, `tools/mobs`).
- **Style**: Half-Life 1. Straight edges, pointed shapes, low polygon models, pixel textures. Nothing round or bumpy except trees, columns, bottles and the like. Things have a reason to be
  where they are. Dark, moody, not Christmas.
- **Decide yourself.** When something is open, take the simplest version that fits the plan and write the question down. Only write to the coordinator if you are blocked or if you find
  something that breaks the work of the others.
- **State** in `docs/<task>-progress.md` in your branch after every step: done, next, open, changed files, how to try it. Somebody else must be able to go on after a usage limit. Commit it.
- Don't think about usage limits. Do the work as well as you can, look at your own pictures critically, and stop when it is good, not when it works.

## Finished means

It works in your `-try` folder with Neon's settings (`stage.py --config`, `mega.py play`), everything is committed, and the last message says in plain words: what is there, how to start it, what
was tested, what was not, what needs a decision, and what the coordinator has to do to merge it.

## Two people change episode one

`beginning` and `swamp` both change `episode1`. Each works on a copy: copy `mapsrc/episode1` to `mapsrc/ep1start` or `mapsrc/ep1swamp` and correct the names in it. **All
changes in one new file** (`start.py`, `swamp.py`), called from the end of `extra.py` with one line; changes in `layout.json` as few as possible, listed in `notes.md`. Then merging is copying one file and one
line. Stay in your part of the map: `beginning` has `they2`, `swamp` has `they7` to `they10`. For quick tries make a map with only the areas you need.
The weather changes for everybody: the coordinator replaces `trigger_weather` with zones (boxes that say which weather and which sun is in them). Write down which weather you want where, and don't build on the old triggers.

## The four tasks

### Speed and visibility

Neon played all maps at 3440x1440 (144 Hz) and says: it gets slower the further one goes, most of all in `episode1`; "culling works, but feels awkward: often it culls more than needed and causes pop-in"; huge stutters now and then;
water that is invisible, also from below. Their reports with picture, place, settings and frame rate are in `work/whole-try/HungerRedux/reports/` (read only; `bug_goto` goes there). 53 frames in `episode1` at -4210 -23060, 67 in `episode2`.

- Measure first, and separate **place** from **time**: the same spot right after loading and after a long session (many corpses, gibs, decals, wounds, sounds). Known: the processor takes 15 to 25 ms in `episode1`, originals 6 to 7; 9 to
  12 ms of it is `ref_gl` (`r_cpu_profile 1`). Number of objects stays the same. For the ragdolls themselves see below.
- Goal: 144 frames nearly everywhere at Neon's settings, no worse than 7 ms processor time in normal places, no hitch over 30 ms while walking. Say honestly where it isn't reached and why. No settings turned down secretly, no picture made worse.
- Visibility (`engine/engine/common/mesh_vis.c`): places of 192 units or more with six points each miss narrow views, so things pop in. Make it safe first (nothing that can be seen is ever missing), then fast. An automatic test: from random places where a player can stand, what is
  really visible (rays to the corners of things) against what the file says. Water surfaces and other brush objects from both sides; find out why the water vanishes.
- Stutters: record the longest frames with their cause (loading a model or sound the first time, saving, rebuilding geometry, shaders, many monsters waking up at once) and repair the big ones.
- Grass: 450,000 blades are shared by a whole mega map, so it is thin; grow it around the player, if it costs nothing.
- Loading in parts only if the rest isn't enough.
- Not yours: weather zones and the sun, and the limit of 64 ragdolls (`gl_ragdoll.c`, `ragdoll_physics.*`): the coordinator does both. If corpses cost time, say so.
- Before measuring hold all three window places for a short time, so that nobody else draws; the others compile, so repeat what looks odd. If `world.vis` or the lightmap format changes, all maps have to be baked again: say so, the
  coordinator does it once at the end.

### New beginning

Everything in the plan under "1. The opening ride, polished" and "2. A new start for `they2`". It replaces `thintro`, `they1` and the beginning of `they2`: a new game starts with the ride, the ride ends in the river, and the player wakes up in a small new place that is part
of episode one. Neon likes the ride a lot; keep its course and its scenes.

- Look at pictures of it the way a critic would: too bright, ground too shiny, trees that float, holes in the car, someone in every window, barren end, round shapes in the car. The list in the plan is Neon's own.
- The frame rate of the ride (about 100) is limited by the processor: how the ride is built (number of objects and materials) is yours. The renderer itself belongs to "speed"; tell them what you find through your progress file.
- Engine and key sounds were "really bad": model a real one. An engine is a row of firing pulses through resonances, with idle that is uneven, load and gear changes; a starter is a whining motor with compression strokes; a key is several short metallic clicks. Compare spectra and envelopes
  with recordings that are already in the game folders (cars, doors, keys), because you can't hear it.
- They1 should be a place one can visit later, but that is not part of this. Keep the end of the road so that it could be connected.
- `they2`: why the player has to swim into the pipe must be clear without text. The first idea is in the plan; a better one is welcome. Very compact. After that the known way through the valley starts, nothing behind it changes.
- The ride is its own map with a level change to episode one. Save and load during the ride still have to work.

### Swamp

`they7` to `they10` of episode one (look for "swamp" in the names of the originals). It is very short. Design one more section in the middle of it: free to invent, Neon wants to see what you come up with, and allows any new assets ("go wild, just keep the aesthetic more or less intact").

- First look at the originals: what comes before and after, what the player has with them, what the place tells. Then write a one-page design in `docs/swamp-progress.md` (idea, route, landmarks, one surprise, fights, a quiet moment, what is found) before building.
- Show the new enemies, mosquitoes most of all: `sdk/dlls/th_enemies.cpp`, `tools/mobs`. Know their behaviour before placing them. Items follow `docs/balance-pickups.md`.
- Ideas, not orders: sunken cabins, boardwalks that break, a boat, a drowned church or graveyard, a pumping boat, gas that glows, a nest, water that is too deep in places. One strong landmark that is seen early and reached late.
- The world of a swamp is the danger: reeds, dead trees, roots, mud, planks, fog. Make the assets in the style of the game. Trees as real objects with a solid trunk, not as painted walls.
- Room for it: move everything behind the cut, or find free space (`tools/map_overlap.py`). The way in and out at places where both sides are the same as before. Monsters need nodes and the ground has to be walkable for them.
- Speed counts: look at the frame time, share models, few materials.

### Fire and molotov

"5. Fire and the molotov" in the plan. Neon: "fire should be a nice volumetric effect, it should spread, throwing molotov should create a flaming puddle, prepare the foundation to assign some materials or puddles as flammable. enemies should catch on fire like in hl2, which scorches their models as well", and "it would be really cool to have
dynamic liquid inside the bottle".

- Fire on the server is the truth (new files, `sdk/dlls/fire.cpp`): cells on surfaces with fuel, heat and age, spreading over what is flammable, a limit for their number, damage, light, sound; put out by water and rain; saved and loaded. A list that says which textures and objects burn and how well
  (`flammable` for objects, a text file for materials); spilled puddles are the same thing.
- The effect in the renderer (`rtgl1`, `engine/ref/gl`): real volume, ray marched noise shaped by the cells, with smoke, embers and light that flickers and lights the smoke. Many flames share one volume pass; it has to stay below 1.5 ms at 3440x1440 for a normal puddle. Think
  of FSR, denoisers and the pixel look of the game. `speed` works in the same folders: new files, small hooks.
- The bottle in the hand: glass, a burning rag, and liquid with a surface that tilts and sloshes from movement and turning (a damped spring for the surface normal, cut in the shader or the mesh), and foams a little. Light it with a lighter, hold to throw further. An item in the inventory with a
  pickup model and icon; how it fits the balance is in `docs/balance.md`.
- Enemies burn: catch fire, panic, scream, run, die; models scorch step by step and stay so as corpses and ragdolls, `.mdl` and `.glb` both. Fire jumps from them to what is flammable. The player burns as well and can put it out in water.
- A small test room made by a script, with wood, grass, a puddle, water, rain and some zombies.
- The interface between engine and game (client 10, renderer 4 in `AGENTS.md`) can be extended at the end of the structures; everything is built and deployed together.

## State of the coordinator (2026-12-24, 19:10)

- **Live** since 18:56: `work/editor` has all joined maps, the asset library, programs of commit 276b8d7a0 (`tools/golive.py whole-try`). Before: `work/editor/before-deploy-2026-12-24-1856`. Neon's 14 reports are copied to the live `reports` folder. `active-feature.json`: code is `work/assets-src`.
- **Pushed**: `master` = 276b8d7a0 on GitHub. Neon approved commit and push of the new default on 2026-12-24.
- **Legacy**: old repositories and folders packed and checked in `archives/legacy-2026-12-24`. Left until the four are done, they may link to it: `mesh-maps`, `mesh-maps-src`, `editor-src`, `ride`, `ride-scene`, `whole-try`; `inventory` holds the real `valve`.
- **Weather zones**: done and compared on `episode1` (they4, they8 like the originals). `episode1` is baked with them; the other four get theirs with the one build and bake after the merges.
- **Corpses**: done. `sv_corpses` 40, limit 192 ragdolls, tremblers rest after 10 s. Tried on they4: 51 bodies became 40 out of sight, new ragdolls work.
- **Tests**: never cut a test off with `timeout`: the game is then closed from outside while it loads. Three or four big maps at once fill the graphics card (3.8 GB each): "result -2" means that, not a bug.
- Trial merges of all four branches (19:28): no conflicts.
- **Next**: merge `speed`, `fire`, `beginning`, `swamp` one by one as they finish, all maps built and baked once, regression tests once, play folder for Neon, then live and push. USB backup when the stick is in (`E:`).

## Second round (2026-12-24, 23:25)

Neon played all four folders. The sessions got the full words and the T reports (kept in `work/reports-kept/2026-12-24-try`) and work on:

- **beginning**: whole monologue of the radio, slower car that brakes at the bend and for the crab, cheaper trees; gorge without zombies and noise, short waking up, kick the car door open, wrong outlines and the crash when using a zombie.
- **swamp**: fuse for the box before the lever works, lever moves, fatty with eggs, handwritten DON'T OPEN, weaker lamps, poison hurts, six reports. The way back stays open.
- **fire**: burning zombies get slow and keep attacking, no running around.
- **speed**: three places in episode one where the processor chokes.

**Approved by Neon**: "i'd say send them to work on those, then merge and lets me try everything at once. we'll place molotovs and such later." So when they are done: merge speed, fire, beginning, swamp into `assets`, take over the maps (`ep1start` and `ep1swamp` into `episode1`), build and bake all big maps with their weather zones, full regression run once, one folder with everything to play. Not into the live game and not pushed before Neon has played it.

Swamp: the zone of the new section has the weather `they7`, box -1000 -8300 -400 to 2900 -4500 900.

## Merge (2026-12-25, 0:25)

All four second rounds are merged into `assets` (beginning, speed, fire, swamp). `mapsrc/episode1` has the gorge and the swamp section. Found while merging:

- A bottle at rest lost its liquid (kept vertices of `gl_still.c` and the liquid of `gl_liquid.c`): fixed in `R_StudioStillKey`.
- `swamp.py` and `start.py` use the same names: each runs with its own copy of the names in `extra.py`.
- `work/maps/extra` has the layout of a game folder: what the maps need and the live game does not have yet (ride, fire). `mega.py` puts it into tests and play folders
  (`MEGA_EXTRA`). When this goes live, these files go into the content of the live game, and the folder can go.
- `work/vis-merge` has the visibility of all maps (`MEGA_VIS`).
- Known: `!TH_SCREAM1` (they9, "lavaman") can never be heard, because the first line of `sentences.txt` has the number 0. As in the original.

### Stopped at 0:50 for a restart of the PC (Neon's main monitor went black, cause unknown, maybe the load of the tests)

Done: merge, builds, light of all five big maps (`work/maps/<map>/baked`), visibility in `work/vis-merge` (0 missing; finale 1 of 400 places from another seed), names, walls and ladders of episode one.
Next:
1. Not three windows and a bake at once any more; ask Neon whether the screen is fine first.
2. Walks of episode one, all that have no fresh log or did not finish: from `they7-swamp` on, and the others whose result was lost (`mega.py walks episode1 NAME...`), one or two at a time.
3. `regress.py` does not know `work/maps/extra`: `world` and `convert` report missing `v_molotov.mdl`/`w_molotov.mdl`. Take the folder in, run `world`, `convert`, `blender`, `play` again. `script`, `room`, `edit` were clean.
4. The copy for Neon: `MEGA_VIS=work/vis-merge python tools/worlds.py --play all-try` (a new game begins with the ride), start it once hidden, hand it over. Then Neon plays; live and push only after that.

### After the restart (1:05)

- The screens went black because Windows switched them off after 15 minutes; Neon wanted that off, it is (`monitor-timeout-ac 0`).
- `work/all-try` is made: everything merged, a new game begins with the ride. Started once hidden: ride, gorge, swamp, molotov, saving, loading, episode two. **Neon plays it since 1:03.**
- All 36 walks of episode one pass. `regress.py`: `script`, `room`, `edit`, `world`, `convert`, `blender` without differences; `play` 46 of 58 maps without differences, the other twelve did not run
  (script too long with two windows, fixed): they50 to they56, they6 to they9, thintro. Run those when nobody plays: `regress.py --built --maps they50,... play`.
- Speed of the new places and of episode2, episode3b, finale: `tools/profile/play.py`, not measured yet, when nobody plays.
- Neon asked how maps are best made. Proposed: one toolbox for building, quick previews of one section, automatic checks (clipping, stretched, one-sided, floating), F10 changes that survive a build, a sketch
  before each new place. Not approved yet.

## Third round (2026-12-25, 1:30)

Neon played `work/all-try`: "all works, the speed is much much better, maybe even more stable than before the mega maps", the ride has 144 frames. One huge problem: the game stops
after a while with "Too many geometry infos: the limit is 8192". Neon's plan, approved: the speed session repairs that; the coordinator builds the tools for making maps (moving and turning clutter in F10, a kit of building parts,
quick previews, checks, one tree system); one session makes the sound system, one the navmeshes. The rules above hold for all.

| Task | Code (branch, cut from `assets`) | Playable result |
| --- | --- | --- |
| Crash | `work/speed-src` (`speed`, brought up to `assets`) | `work/speed-try` |
| Sound | `work/sound-src` (`sound`) | `work/sound-try` |
| Navmeshes | `work/navmesh-src` (`navmesh`) | `work/navmesh-try` |
| Tools for maps, trees | `work/assets-src` (`assets`), the coordinator | `work/all-try` |

What the two new ones should do: [map-migration-plan.md](map-migration-plan.md), "7. Navmeshes and sound".

- **Whole game with everything that is merged:** `MEGA_VIS=<ROOT>/work/vis-merge python tools/worlds.py --play <name>-try`. Files that the live game does not have yet are in `work/maps/extra`. Set `MEGA_VIS` for all tests with big maps.
- **At most two windows with graphics** at once (`regress.window()`); while Neon plays only one. Neon's screens went black once under the load of three windows and a bake.
- **Downloads**: Neon has allowed OpenAL Soft 1.25.2 (sound) and Recast & Detour 1.6.0 (navmeshes), nothing else. Unpack into a new empty folder outside of the code, look at it, then take only what is needed, with the licence.
- The limits were reset at 1:25. Still: commit after every small step and keep `docs/<task>-progress.md` current from the first hour on: goal, done, next step, how to test.
- About 50 GB are free on the disk. Remove your own old test folders with `mega.clear`.
- Neon and the coordinator are working on `tools/`, `rtgl1/Source/LiveEditor*` (F10), trees and `engine/ref/gl/gl_vegetation*`: tell the coordinator before you change anything big there.

Live since 2026-12-25 19:08 (first 18:40, then the weather fix): the merged version that Neon played as `work/new-try` (ride, gorge, swamp, fire, sound, navmeshes, editor, items). What it replaced is in `work/editor/before-deploy-2026-12-25-1840` and `-1908`. The files that belong to it (sounds, models, `rt/data`) are in the content repository now; `tools/golive.py` copies them.
