# The new section of the swamp: "Mosquito Control"

**State (2026-12-25, 0:00): second round done after Neon's playtest. Built, light baked, `work/swamp-try` refreshed. Not merged, not deployed, not pushed.**

Try it: `work/swamp-try/StartGame.cmd`. It starts in they7, shortly before the bend, with umbrella, Colt and Winchester. The first start works out the
ways of the monsters once ("Node Graph out of Date"). The presentation of new weapons is off in this folder.

## Second round: what Neon wished after playing (2026-12-24)

| Wish or report | Done |
| --- | --- |
| Lamps too strong, most of all at the tower | the violet lamps from 900 to 240 each, flicker from 150 to 40, its glow smaller, deck 14 to 6, hut 9 to 5, gate 10 to 4, eggs and poison glow half or less |
| The lever does not move | `func_lever`: swings down, stays when there is power, falls back when not |
| Fuse puzzle | the fuse lies beside a dead man between the stairs and the hut, the open box in the hut has two fuses and an empty place. New parts, see `puzzle.cpp` below |
| Fatty with eggs | `monster_th_fatty_eggs`: paler, greener, 17 eggs on his back; 2 (easy) or 3 mosquitoes hatch when he dies |
| Sign of the shed | "Don't Open", painted by hand |
| The way back | stays open, as it was |
| 225126 text wall (leaves) | the picture runs on along the wall and around the corners |
| 225144 green stuff | hurts the player, 10 a second. The pool is narrower, there is a way around on both sides |
| 225209 wood clipping | the branches of the hollow tree begin inside its wood |
| 225309 sign clipping | moved away from the tree |
| 225328 fence one sided | both sides, also barbed wire, moss and leaves: two faces on the same points had become one |
| 225404 noise at the shed | ends when its door breaks |
| 225527 | the folder of this report is empty |

Checked on the small map: lever without the fuse, taking and inserting it, saving and loading with the fuse in the pocket, in the box and with
the lever down, the shed, poison (40 health in 4 s), eggs hatching. the texts (tests need `hud_draw 1` to show any).
On the full map: `they7-swamp`, `swamp-they7`, `swamp-tree` pass, 8 holes as before, 0 names missing; the try folder started with Neon's settings.
Not tested: the fight as a whole by somebody who shoots, how much harder the eggs make it, frame rate, sounds by ear. The walks to and from
`they8` were not repeated (nothing changed there).

## Tests

(First round; the walks past changed places were repeated, see above.)


| | |
| --- | --- |
| Walks with keys, no enemies | leg by leg on the small map, both directions, both ramps. On the finished full map `they7-swamp`, `swamp-they8`, `they8-swamp`, `swamp-tree` pass. `swamp-they7`, `they7-they8`, `they8-they7` passed on the build before the last changes (table, mud, boulder, crew) |
| With enemies | landing to the hollow tree without god mode, no shot fired: 84 health left. Mud and station in single runs with god mode |
| The lamp | three waves come, spit, and all ten mosquitoes alive at 25 s burn within about 11 s. The fatty breaks out and hunts the player on the platform. The gate opens. Seen before the last changes, which did not touch it |
| Save and load | twice in the middle of the fight (before and after the lamp burns): everything goes on |
| Closed? | 120,000 rays from 49 places inside: none gets out. The search of the editor says 8 holes for the whole map, `episode1` has 5; the others were not looked up one by one |
| Names, crossing walls | 0 missing, 0 in the way (the walls on the build before the last changes) |

**Not tested:** frame rate; the whole way in one go by a person who shoots; whether the fights are too hard or too easy; how the sounds sound (they are made
by a program, nobody has listened); easy and hard; the span that breaks was walked, not looked at while it falls; all walks and scenes of the other
places of episode one were not repeated (nothing there was changed except the tunnel).

## Open

- **Walking monsters get stuck on slopes** in maps made from Blender (seen with `monster_zombie` on a bank of 30 degrees: it stands with its box in the
  ground). That is the engine or the game DLL, not this map, and may matter for all joined maps. Here they stand on flat ground instead.
- Zombies under water see nobody on land, so the mud has none in the water.
- A fatty finds the way into the hut slowly: who stays inside is safe from him for a while.
- For Neon: is the lamp fight long enough (33 s)?


Branch `swamp`, map source `mapsrc/ep1swamp`, everything in `swamp.py`. Try it in `work/swamp-try`.

## Idea

The county has a station out here that fights mosquitoes: drums of poison, a fogger truck, and an enormous electric bug lamp on a
steel tower. The poison leaked for years. The mosquitoes grew, the crew died, and got up again. The lamp still flickers a little.
The player needs its generator to open the sluice, which is the only way on. The noise calls everything in the swamp. Then the lamp
has warmed up, and does what it was built for.

It is a 1960s B-movie in one picture, it explains the new enemy without a word of text, and the player beats a swarm with a machine
and not with ammunition they don't have.

## Where

The rock tunnel between `they7` and `they8` bends at -800 -6244. A rockfall closes the bend; you see through a slit that the way goes on
behind it. The outer wall has broken open before and after the rockfall: out to the east, and back 200 units further. East of
there nothing exists, so no other map moves.

## Route (north side first, clockwise, back in the south-west)

| | Place | What happens |
| --- | --- | --- |
| 1 | **Landing**: jetty, sign, sunken boat | The view: black water, dead cypresses, far behind a wire fence a tower with a violet light that flickers. Quiet, frogs. A dead county man on the jetty; one mosquito leaves him and becomes the first enemy, alone |
| 2 | **Boardwalk** over the water | Two more from the trees. One span breaks under the player: waist-deep water, leeches, a slanted plank leads out again on both sides |
| 3 | **Trapper's cabin** on stilts | The quiet moment. A lamp still burns, a bed, a stove, medkit and shells. From the back door the tower again, closer |
| 4 | **The hollow tree** | A fallen giant trunk is the bridge to the south. Inside are the glowing eggs. Two hatch when the player is between them: the first surprise |
| 5 | **Mud island** | Reeds, the sunk fogger truck, leaking drums. Three of the crew lie there, one of them in the poison, and get up |
| 6 | **Station** on stilts | Fence, hut, generator, tower, a shed in which something heavy hits the door |
| 7 | **The lamp** (the set piece) | Generator on: lights, noise, three waves of mosquitoes in 25 seconds, the shed door breaks and a fatty comes out. Then the lamp is at full power: every mosquito turns to it and is burnt. Its foot sparks too, and roasts who gets too close: fatty and player |
| 8 | **Sluice and channel** | The gate rises. A concrete channel leads back into the rock, behind the rockfall |

The landmark is the tower: seen from 1, 2, 3 and 5, reached at 6. The fence stands in the water in front of it, so nobody swims there.

## Fights and items (Normal)

They come with umbrella, Colt and Winchester. 4 + 2 + 9 mosquitoes (18 health, most of them for the lamp), 3 zombies, 1 fatty (350),
4 leeches: about 900 health, as much as `they7`. Found: 9mm at the dead man, medkit and 9mm in the cabin, shells in the hut of the
station; easy adds a medkit and 9mm there. Same amounts per health as in `balance-pickups.md`.

## Weather

As in `they7` and `they8` (the same green fog), from the tunnel through the whole section. No triggers of its own.
Box for the zone: -1000 -8300 -400 to 2900 -4500 900, weather `they7`.

## The fight at the lamp, second by second

The lever in the hut fires `swpower` (a `multi_manager` with 16 targets, the most it can have):

| Seconds | |
| --- | --- |
| 0 | the generator starts; 3.4 the lights of the station go on |
| 4.5, 11, 18 | three mosquitoes each, from the trees around |
| 9 | the shed door breaks, the fatty comes out |
| 25 | the lamp burns. Every mosquito turns to it and is burnt; its foot (the transformer) hits whoever stands close |
| 33 | the sluice gate rises |
| 36 | the noise of the swarm ends |

## Files

New: `sdk/dlls/swamp.cpp`, `swamp.h` (`th_buglamp`), `sdk/dlls/puzzle.cpp` (`func_itemslot`, `func_lever`), `tools/scenes/swamp_sounds.py`,
`tools/scenes/swamp_pictures.py`, `tools/mobs/fatty_eggs.py`, `tools/inventory/make_fuse.py`, this file.

Changed old files:

- `sdk/dlls/th_enemies.cpp`: an include and four small hooks in `CMosquito`: the lamp draws it, it does not spit then.
- `sdk/dlls/th_enemies.cpp`, second round: the class `CFattyEggs` after `CFatty`, one line in `g_mobs`.
- `sdk/game_shared/inventory_shared.h`: the key item `INV_FUSE`, last in the list and in the table. Client and server use it: build both.
- `tools/mobs/source.py`: `HUNGER_CONTENT` names the content repository, for worktrees, which have none of their own.
- `sdk/dlls/CMakeLists.txt`: `puzzle.cpp`, `swamp.cpp`.
- `tools/mega.py`, `bake`: takes the lock `measure` as well. A bake and a speed measurement (`tools/profile/play.py` of the branch `speed`) each held
  some of the three windows and waited for the other forever. **Other branches have the old line**, keep this one when merging.
- `tools/mega.py`: a map may bring its own files in `<source>/files` (the layout of a game folder: sounds, models). `own_files`, one
  line in `run`, two in `game_folder`.
- `tools/Feature.ps1`: the commit `53fc40fa0` from `assets` (builds at the lowest priority), picked on request.

In the content repository: `.workspace/mapsrc/ep1swamp` (table of what differs from `episode1` at the top of its `notes.md`).
`mapsrc/swampquick` is a small map of they2, they7, they8 and the section that builds in ten seconds; it is not committed and can go.

## `th_buglamp`

Off until something fires its name, then on; fired again: off. `radius`: how far it draws mosquitoes (2500), `reach`: how close they are when it
burns them (90), `target`: an `info_target` at its foot, `footreach`: how close to that everybody gets hit (100). Can stand in any map.

## Parts for small puzzles (`puzzle.cpp`)

They work in any map. The item itself is `item_inventory` (keys `item`, `model`, `target`), which was there before; a new item is made with `tools/new_item.py` (`docs/adding-items.md`), which adds one more row
at the end of `inventory_shared.h` and two pictures in `gfx/inventory`.

| Entity | Keys |
| --- | --- |
| `func_itemslot` | Takes `count` pieces of `item` from a player who uses it, then fires `target`. Otherwise it shows `message` and fires `failtarget`. Is a **master**: doors, buttons, triggers and levers with its name as `master` work once it is filled |
| `func_lever` | Turns by `turn` (pitch yaw roll) around its origin with `speed` and fires `target`. `wait`: seconds until it goes back, -1 never. If its `master` does not allow it, it falls back with a dull click, shows `message` and fires `failtarget` |

Both: `noise` when it works, `noise1` when it does not; the lever has `noise2` for the pull. In the station: the fuse lies beside the dead man
between the stairs and the hut, the box in the hut shows two fuses and an empty place, the lever needs the box.

`monster_th_fatty_eggs` is the fatty with another model; when he dies the eggs burst and 2 (easy) or 3 mosquitoes come out. The burning lamp
draws them like the others. Made by `tools/mobs/build.py fatty_eggs --out DIR`; `fatty.glb` is unchanged.

## How to merge

`check` says NOT FINISHED for `episode1` already (5 holes, one ladder, both from the originals). With the section it is 8 holes, see Tests.

1. Code: merge `swamp`, build the SDK (both DLLs). In `inventory_shared.h` the branch `fire` appends an item, too: `INV_MOLOTOV` first,
   then `INV_FUSE`, in the list and in the table.
2. Map: copy `swamp.py`, `pictures/`, `things/`, `files/` into `mapsrc/episode1`; the two lines at the end of `extra.py`; the entries of
   `textures.json` (episode1 has none so far: copy the file); the walks `*swamp*` of `layout.json`. **Not** `"try": true` and **not** `script.lua`.
3. `mega.py build`, `check`, `bake` for `episode1`.
4. `files/HungerRedux` (sounds, `models/items/fuse.glb`, `models/characters/enemies/fatty_eggs*.glb`, `gfx/inventory/fuse*.png`) must reach the
   game: `mega.py play` copies it. For the live game it belongs into `HungerRedux` of the content repository.
5. The zone of the weather, see above.
6. The way of the originals through the tunnel is closed from then on. The walks `they7-they8` and `they8-they7` start south of the rockfall and still pass.
