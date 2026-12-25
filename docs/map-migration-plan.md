# Moving all original maps to mega maps

A plan, 2026-12-24. Nothing of this has been started. The numbers were measured on the 58 original `.bsp` files: where the
landmarks put each map, whether the walls on both sides of a level change are the same, and which maps take up the same space.

## The groups

| Group | Maps | Size | Objects | State |
| --- | --- | --- | --- | --- |
| Ride | `thintro`, `they1` | | | The new opening ride exists. `they1` comes back later as a place to visit |
| **A** Episode one | `they2` to `they14` | about 550 x 700 m | 3,990 | `they2` to `they5` are joined. The other crossings match, except the last |
| **B** Episode two | `they16` to `they29` | about 280 x 380 m | 5,120, with `they15` | Matches, but is folded: five pairs of maps lie in each other |
| **C** Episode three, way there | `they30a` to `they41` | 490 x 460 m | 2,710 | Matches. One pair of maps lies in each other |
| **D** Episode three, way back | `they43` to `they47` | 240 x 470 m | 1,180 | Matches. Mostly the places of C again |
| **E** Finale | `they48` to `they53` | 190 x 285 m | 1,370 | Matches. One pair of maps lies in each other |
| Single | `they15` (cutscene), `they30`, `they42`, `they54`, `they55`, `they56` (credits) | | | Reached by jumps only. Converted as they are |

Lamps and node points are not counted as objects. Positions stay far inside the world's limit of 131,072 units.

**Real jumps**, where both sides are different places: `they14`-`they15` (a cutscene in a small room), `they29`-`they30`, `they30`-`they30a`, `they41`-`they42`,
`they42`-`they43`, `they47`-`they48`, `they53`-`they54`, `they54`-`they55`, `they55`-`they56`. They stay level changes.

## Where it does not fit by itself

| Place | Problem | Proposal |
| --- | --- | --- |
| `they19`-`they20` | Two crossings, by water and by road, that disagree by 672 units | Keep the road exact, make the water way 672 longer or shorter |
| `they22`-`they23`-`they21` | 4 units off | Move one door frame |
| B: `18/29`, `20/25`, `20/26`, `23/24`, `27/29` | Maps that are not neighbours take up the same space | Pull them apart and stretch the ways between, as with `they2`-`they3`. `23/24` may be the same rooms, then one is cut |
| C: `30a/41` | The same, small | As above |
| E: `48/52` | The same, 60 % of the shared box | As above |

D against C: `they44` is wall for wall `they37`, `they45` is 84 % `they36`; `they43` and `they46` share a fifth to a quarter of
their walls with `they38` and `they35`.

## Order

1. **Valley into the real game.** Fix the corner above the tunnel entrance first, then look for more of that kind with a
   tool that finds walls of one map inside the rooms of another. Needs a deploy, because the dive uses the new `info_current`.
2. **Tools.** The scripts that joined the valley know only its four maps. They become one tool that takes a layout file (offsets,
   cuts, which map keeps which side) and one check that runs for any mega map.
3. **Bug reports with `T`**, before the first mega map is played. The asset browser is built next to the maps, by one agent: it is
   the only one that changes editor code.
4. **Pilot: E.** The smallest group, and it has a pair that overlaps. One agent, with the written rules. What goes wrong here is
   fixed in the rules and tools, before it can go wrong four times.
5. **A, B, C, D**, one agent each, at most three at a time.
6. **Singles**, with the converter alone.
7. **Speed and loading in parts**, measured on the finished maps.

## Two tools for the polish

Agents do the bulk of the map work, Neon polishes in the game. For that the editor gets two more things, wished on 2026-12-24.

### Bug reports with one key

`T` while playing or in F10 (the key is free, and can be changed): the game pauses, a small text box opens, type a few words, Enter.

- Saved in `HungerRedux/reports/<map>_<time>/`: the picture without the text box, the text, map, position and view, what is in
  the middle of the picture (object, wall, texture, distance, which original map it comes from), the version of the map and of
  the game, settings that differ from the default, the last lines of the log, and a saved game.
- `rt_snapshot` exists and does a part of it: picture, map, camera and settings. It has to be typed and does not know what one is
  looking at.
- A list with the states *new*, *fixed*, *checked*. A command goes to the place of a report, so that Neon can check a repair quickly.
- Reports wait in the folder until a session reads them. They do not wake one up.

### Asset browser

A window in F10: small pictures, search, categories. Click one, place it, snap it to floor or wall, turn, copy, delete.

- **Filled from the original maps.** They have 5,146 small brush objects (up to 160 units), 2,928 of them different; 846 are used
  more than once. That is still too many to scroll through: shards of glass and single boards are left out, parts that stand together
  (a table lamp and its shade) are put together, and the rest is sorted. 23 models are placed by maps, too.
- **What belongs together stays together**: a lamp brings its light, glass breaks, a crate can be pushed.
- **Own assets**: put a `.glb` into the folder, or choose *Add*. It is copied into the library, gets a picture and can be used again
  in every map. *Save selection as asset* does the same with something that is already in a map.
- Placed assets are saved in the `map.json` of the map, as references. If the asset changes, it changes everywhere.
- Assets come from the mod: private content repository, never GitHub.

## How the agents work

- One agent, one group, one Blender project, one private game folder. No agent changes engine code or shared tools. If something
  is missing there, it reports it, and it is fixed once for all.
- Agents are started from the main session. It checks each result itself before Neon gets to see it.
- All of them share one graphics card. Test windows wait for a free place: three at the same time.
- Backup to the USB stick after every finished mega map and before every deploy, if the stick is plugged in.
- The real maps, the live game and GitHub are not touched. Each map goes into the game after Neon has played it.

## Rules for the maps

- As close to the original as possible. New geometry only where two maps have to be connected, or pulled apart.
- Straight and pointed, like Half-Life. Nothing round except trees, columns and the like. Textures from the maps on both sides.
- Long ways stay swimmable: at most 10 seconds under water without air.
- Every place that exists twice is cut to one. Entities too: monsters, triggers, doors, items.
- Scenes keep their triggers. Lua only where the original logic cannot work in a joined map.

## A map is finished when

1. The game finds no holes, and no wall of one map stands inside a room of another.
2. A player with real key presses has gone through every crossing, in both directions where the original allows it.
3. No invisible walls or sky at the crossings; the weather changes there.
4. Every trigger, script and door still finds its target, and nothing exists twice.
5. Every scene at a crossing has been started once and compared with the original.
6. A saved game from the middle of the map loads.
7. Pictures of each crossing were looked at, in the old and in the new map.
8. The frame rate was measured at 3440 x 1440 at the heaviest places.

## Open technical points

- The game allows 2,048 objects at a time, the engine up to 8,192. A, B and C are above 2,048, so this limit has to go up first.
- Monsters far away sleep already, but nothing is unloaded. That is step 7.
- Saved games of the old maps do not work in mega maps.

## Decided

Neon agreed with these proposals on 2026-12-24. The start itself still needs a clear "start".

| Question | Proposal |
| --- | --- |
| D is the place of C, later in the story. One world in two states, or two maps? | Two maps now, exactly as in the original. One world would need every monster and scene of both to know its time |
| Episode one runs into episode two without a jump (`they15`-`they16` match). One map? | Two maps, cut there. Together they would have about 9,000 objects |
| May agents change places to make them better? | No. First everything as it was, then new ideas, one place at a time |

## After the migration

**On hold.** Neon, 2026-12-24 afternoon: finish the migration, leave the extra things in the plan, do not start any of them until
Neon says so. Playtesting is done by Neon.

Wishes of Neon, 2026-12-24, in this order. **Each one starts only when everything before it is finished and tested.** The migration
comes first: tested from the beginning of the game to the end, so that it works well without repairs by hand.

### 1. The opening ride, polished

State: complete from the gas station to waking up in `they2`, about two minutes, only in the folder `work/ride`. The game code it
needs is in the live game, the map is not. A new game still starts with the old intro.

The mood decides everything here: a dark, scary night, not Christmas.

| Part | What to do |
| --- | --- |
| Speed | About 100 instead of 144 frames per second, probably because of the processor. Measure first, then make it faster |
| Light | Too bright everywhere, in the car most of all. Moon weaker, fewer and weaker lamps |
| Ground | Far too shiny. It has to make sense: verge, ditch, mud, grass, stones, tracks |
| Around the road | Looks unfinished and distracts. Trees help a lot; the ground and the edges between them need the work |
| Trees | Many float or stand awkwardly in the ground: put each one on the real height, with its roots in it |
| Windows | Someone stands in all of them. Only a few, most are dark |
| Zombie at one of the signs | Remove |
| Car | Holes in the model, most of them at the back. Many round shapes inside: simplify with taste, PSX look |
| Fuel gauge | Shows empty, has to show full |
| Sounds | Engine and key are really bad: make them again. ElevenLabs perhaps later, Neon decides |
| End | The place where the lightning strikes is barren. Build a real place there |

### 2. A new start for `they2`

The ride ends in the river. Now a very compact new place replaces the beginning of `they2`: the current has carried the car into a
dead end. The player needs a reason to swim into the pipe.

First idea: a narrow gorge with steep walls and an old weir. The storm makes the water rise, the roof of the car is the last dry
spot, and the car has broken the grate of the pipe when it hit it. So the way out is visible, and waiting is no choice. The ride
leads there, and a new game starts with the ride.

### 3. `they12`: a short way out of the pump station

Today one has to walk the whole way back after the button. The room with the button already has a locked door, and the square on
the surface has one, too. Connect the two with a corridor in the style of the station. The player unlocks the door on the surface
**from inside**; from outside it stays locked.

### 4. A longer swamp

It is very short. One more section in the middle of it, with the new enemies, mosquitoes most of all. Free to invent.

### 5. Fire and the molotov

- Fire as a volumetric effect that gives light, spreads and burns out.
- A molotov as an item: it breaks where it lands and leaves a burning puddle.
- A foundation for what burns: materials and puddles can be marked as flammable.
- Enemies catch fire as in Half-Life 2, run and scream, and their models are scorched. It must work for old `.mdl` and new `.glb` enemies.
- Rain and water put it out. Burning things have to survive saving and loading.

### 6. The maps polished, and one kind of tree

Idea of Neon, 2026-12-24, **not started**. Its own person. After the speed work, because real trees cost frames, and never at the same
time as the ride or the swamp on the same map. Neon's collected `T` reports can be fixed by the same person.

Trees are three systems today:

| System | Where it lives | Problem |
| --- | --- | --- |
| Single trees | The renderer draws them from `rt/scenes/<map>/<map>.trees.json`; the game makes an invisible solid box for each (`tree_colliders.cpp`). They replace about 210 tree objects of the original maps | Picture and solid trunk are two things, and neither is in the map |
| Forest edge | Grown by the renderer along the walls with trees on them (`GltfImporter.cpp`, `forestWalls`) | Belongs to nobody, reaches into neighbouring places, can only be erased with circles |
| Tree walls | Flat painted surfaces of the original maps, about 1,000 with `{nm_tree_bkgd` | Look flat from close by |

The goal: every tree is an object in the map, with its trunk solid, that can be placed, moved and deleted in F10 like the things of the
asset browser and moves with its area. The forest edges are grown once by a tool and saved as such objects. In place of the
painted walls: rows of real trees, and behind them something simple and dark that closes the view. What the player can't walk
through today stays closed. Drawn as copies of a few models, simpler ones far away; measured before and after.

### 7. Navmeshes and sound

Asked for by Neon on 2026-12-24, after speed, beginning, swamp and fire are merged. Phases 4 and 5 of Neon's roadmap. They touch
different files (game code; engine sound), so two people can do them at the same time, also next to the map polish.

**Navmeshes** (Recast and Detour)
- Made from `world.glb` when a map is built, for the sizes of our monsters; the same step as light and visibility.
- Monsters ask it for their way. How they fight and behave stays as it is. Original `.bsp` maps keep their nodes.
- Doors, crates and broken walls close and open ways while playing.
- The nodes stay for a while: 2,556 in the five big maps, to compare. Some also mark places where monsters stop to look or work.
- F10 shows the walkable ground and the way of a monster, so that places nobody can reach are seen at once.
- Done when monsters get through all five maps at least as well as with nodes, and into new places without any.

**Sound** (OpenAL Soft)
- All sounds there are must play as before, also spoken sentences and lip movement. Saved games keep running sounds.
- Direction by headphones, muffled behind walls and doors, reverb by the size of the room: asked from the map's geometry. The 141
  `env_sound` of the maps stay as a fallback and for places that shall sound different.
- `sound.json`: groups of variations with pitch, loudness and range. `.ogg` for music and long ambience.
- Done when Neon has listened: nobody else here can hear it.

Both libraries have to be downloaded: ask Neon first.

### 8. Small things that Neon noted

From playing `new-try`, 2026-12-25. Not started.

- [ ] Grass that has burnt should look charred.
- [ ] Lights of the thing in the hand (the lighter, maybe others later) should not light up the fog.
- [ ] Scenes that no longer work since the monsters find their way by themselves, to be repaired by hand one by one:
  - `they6`: the cop, and the zombie he looks at through the window, both walk to the door before they should do anything. Shooting them wakes them.
  - `they5`: the zombie that breaks through the door.
- `they42x` shows parts of other maps. Left as it is, episode three will be reworked.

## Working without Neon

- The state is written down after every finished step in `docs/map-migration-progress.md`: done, in work, next, open questions. Any
  session can go on from there after a break or a limit.
- Finished steps are committed at once. Nothing important stays in temporary folders.
- When something needs a decision, the simplest version that is close to the original is built, and the question is written down.
- Agents use up the limit faster than one session. Near the limit no new ones are started, and the running ones save their state.
