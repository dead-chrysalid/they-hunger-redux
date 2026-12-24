# Moving all original maps to mega maps

A plan, 2026-12-24. Nothing of this has been started. The numbers were measured on the 58 original `.bsp` files: where the
landmarks put each map, whether the walls on both sides of a level change are the same, and which maps take up the same space.

## The groups

| Group | Maps | Size | Objects | State |
| --- | --- | --- | --- | --- |
| Ride | `thintro`, `they1` | | | The new opening ride exists. `they1` comes back later as a place to visit |
| **A** Episode one | `they2` to `they15` | about 550 x 700 m | 3,990 | `they2` to `they5` are joined. The other crossings match, except the last |
| **B** Episode two | `they16` to `they29` | about 280 x 380 m | 5,120, with `they15` | Matches, but is folded: five pairs of maps lie in each other |
| **C** Episode three, way there | `they30a` to `they41` | 490 x 460 m | 2,710 | Matches. One pair of maps lies in each other |
| **D** Episode three, way back | `they43` to `they47` | 240 x 470 m | 1,180 | Matches. Mostly the places of C again |
| **E** Finale | `they48` to `they53` | 190 x 285 m | 1,370 | Matches. One pair of maps lies in each other |
| Single | `they30`, `they42`, `they54`, `they55`, `they56` | | | Reached by jumps only. Converted as they are |

Lamps and node points are not counted as objects. Positions stay far inside the world's limit of 131,072 units.

**Real jumps**, where both sides are different places: `they29`-`they30`, `they30`-`they30a`, `they41`-`they42`,
`they42`-`they43`, `they47`-`they48`, `they53`-`they54`, `they54`-`they55`, `they55`-`they56`. They stay level changes.

## Where it does not fit by itself

| Place | Problem | Proposal |
| --- | --- | --- |
| `they14`-`they15` | Only 8 of 64 walls around the level change are the same | Look at it first. If it is not one place, build a short connection |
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
3. **Pilot: E.** The smallest group, and it has a pair that overlaps. One agent, with the written rules. What goes wrong here is
   fixed in the rules and tools, before it can go wrong four times.
4. **A, B, C, D**, one agent each, at most three at a time.
5. **Singles**, with the converter alone.
6. **Speed and loading in parts**, measured on the finished maps.

## How the agents work

- One agent, one group, one Blender project, one private game folder. No agent changes engine code or shared tools. If something
  is missing there, it reports it, and it is fixed once for all.
- Agents are started from the main session. It checks each result itself before Neon gets to see it.
- All of them share one graphics card. Test windows wait for a free place: three at the same time.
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
- Monsters far away sleep already, but nothing is unloaded. That is step 6.
- Saved games of the old maps do not work in mega maps.

## For Neon to decide

| Question | Proposal |
| --- | --- |
| D is the place of C, later in the story. One world in two states, or two maps? | Two maps now, exactly as in the original. One world would need every monster and scene of both to know its time |
| Episode one runs into episode two without a jump (`they15`-`they16` match). One map? | Two maps, cut there. Together they would have about 9,000 objects |
| May agents change places to make them better? | No. First everything as it was, then new ideas, one place at a time |
| `they14`-`they15`, if it is not one place | A short built connection, so that episode one has no jump |
