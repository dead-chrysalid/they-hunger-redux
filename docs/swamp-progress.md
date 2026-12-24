# The new section of the swamp: "Mosquito Control"

STATEHERE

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
| 5 | **Mud island** | Reeds, the sunk fogger truck, leaking drums. Three of the crew get up from the mud |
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

New: `sdk/dlls/swamp.cpp`, `swamp.h` (`th_buglamp`), `tools/scenes/swamp_sounds.py`, `tools/scenes/swamp_pictures.py`, this file.

Changed old files:

- `sdk/dlls/th_enemies.cpp`: an include and four small hooks in `CMosquito`: the lamp draws it, it does not spit then.
- `sdk/dlls/CMakeLists.txt`: `swamp.cpp`.
- `tools/mega.py`: a map may bring its own files in `<source>/files` (the layout of a game folder: sounds, models). `own_files`, one
  line in `run`, two in `game_folder`.

In the content repository: `.workspace/mapsrc/ep1swamp` (table of what differs from `episode1` at the top of its `notes.md`).
`mapsrc/swampquick` is a small map of they2, they7, they8 and the section that builds in ten seconds; it is not committed.

## `th_buglamp`

Off until something fires its name, then on; fired again: off. `radius`: how far it draws mosquitoes (2500), `reach`: how close they are when it
burns them (90), `target`: an `info_target` at its foot, `footreach`: how close to that everybody gets hit (100). Can stand in any map.

## How to merge

1. Code: merge `swamp`, build the SDK (server DLL).
2. Map: copy `swamp.py`, `pictures/`, `things/`, `files/` into `mapsrc/episode1`; the two lines at the end of `extra.py`; the entries of
   `textures.json` (episode1 has none so far: copy the file); the walks `*swamp*` of `layout.json`. **Not** `"try": true` and **not** `script.lua`.
3. `mega.py build`, `check`, `bake` for `episode1`.
4. The sounds of `files/HungerRedux/sound/swamp` must reach the game: `mega.py play` copies them. For the live game they belong into
   `HungerRedux/sound/swamp` of the content repository.
5. The zone of the weather, see above.
