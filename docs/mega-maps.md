# Mega maps from a layout

How the original maps become a few big ones without working by hand in Blender: a layout file says where each map lies,
what is cut and what is built. `tools/mega.py` makes the map from it, any time again. Read
[the plan](map-migration-plan.md) first: rules for the maps, and when one is finished.

| File | |
| --- | --- |
| `repos/content/.workspace/mapsrc/<name>/layout.json` | places, cuts, walks. Private content repository |
| `.../<name>/extra.py` | everything that is built or changed by hand, as a script that runs in Blender |
| `.../<name>/textures.json` | only where maps disagree on a texture: `build` puts the settings of the single maps together and prints conflicts, an entry here wins. An entry with nothing but the name switches a setting off (also for a map that uses the texture and had no setting) |
| `.../<name>/script.lua` | only if the map needs [Lua](lua-scripting.md) |
| `work/maps/<name>/` | what is made: `joined.blend`, `world.glb`, `facts.json` (all objects as data), pictures, logs |

```powershell
python tools/mega.py new finale they48 they49 they50    # places from the level changes
python tools/mega.py gates finale                       # where the level changes are, and how far they are off
python tools/mega.py build finale                       # about 15 s
python tools/mega.py see finale door 100,200,64,90,0    # photo: x,y,z of the player, yaw, pitch
python tools/mega.py pairs finale they49                # the same places, original and mega map side by side
python tools/mega.py walks finale                       # real key presses
python tools/mega.py check finale                       # everything
```

The valley (`mapsrc/valley`) is the finished example, look at it.

## layout.json

```json
{
 "maps": ["they4", "they5"],
 "areas": {
  "they4": {"offset": [2864, 1536, 0], "gives": [[[-3700, 3600, null], [-3300, 3912, null]], [[-1155, null, null], [null, null, null], "sky"]]},
  "they5": {"offset": [4240, 3408, 0], "gives": [], "changed": []}
 },
 "move": {}, "keep": [], "remove": [], "extra": "extra.py",
 "walks": {
  "cellar": {"from": [100, 200, 64, 90, 0], "do": "+forward|f300|-forward", "reach": [100, 900, 40], "within": 64}
 }
}
```

- **offset**: where the map lies, in game units. The first map is at 0 0 0 and has the start, the sun and the settings.
  Whole numbers, better multiples of 8, unless the originals say otherwise.
- **gives**: boxes (lower corner, upper corner, `null`: endless) where this map gives up its walls, because another map has the
  same place. Where the map is open towards the box, and the other map has a wall there, the gap is closed. A texture as a
  third value closes against everything: `"sky"` where the map looked out over its edge.
- **changed**: boxes where rooms were reshaped by `extra.py`, so that `check` does not compare them with the original.
- **fine**: boxes with a reason, where `check` finds walls in each other and it was looked at: harmless, nobody can see it. The ladder test skips
  ladders with their middle in such a box: for those that were climbed by hand, because the test starts badly there.
- **keep**, **remove**: names of objects. Things that are in a given-up box and exist in the other map at the same place are
  removed by themselves, and whoever asks for their name asks for the twin. What is reported as `ONLY IN` stays: decide on each.
- **walks**: `fN` waits N frames, 60 a second, in steps of ten. Monsters do not attack (`notarget`) unless the walk has
  `"enemies": true`; they can stand in the way. Doors, water and falls are real. At least one walk per map with enemies.
  One walk through every crossing, in each direction that the original allows.

## The order of work

1. `new`, `gates`. Neighbours are right when the offset is 0 at their landmark. Look at both versions of the shared place: usually each
   map has a copy of the first room of the other.
2. Decide where the cut is: in a place where both are exactly the same, best at a door frame or a narrow corridor, never
   through the middle of a room. Give up the poorer copy. `python tools/map_overlap.py layout.json facts.json` finds what stands in the way.
3. Maps that lie in each other but are not neighbours: pull them apart by moving one, and everything behind it, along the
   direction of a corridor. Then make that corridor longer in `extra.py`: move the faces at its end, or build a new piece.
4. `pairs` for each area, `see` from both sides of every cut. Dark places are brightened in the pictures.
5. Walks. If a door is locked until a scene has happened, use the button or trigger in the walk (`fire NAME` in the console), do not remove the lock.
6. `check` until it says ALL GOOD, or until you can say for every line why it is right.

## In extra.py

It runs in Blender after the cuts, with everything from `tools/blender/areas.py`:

| | |
| --- | --- |
| `OB['they5 walls']` | an object. World geometry: `<map> walls`, `<map> sky`, `<map> invisible walls` |
| `read(o)` -> list of `Poly` (`p` corners, `uv`, `mat`, `n`) and `write(o, polys)` | change geometry, in game units |
| `flat(points, texture, look_at)` | a wall, seen from the side of `look_at` |
| `new(name, polys, like, keys)` | a new object in the collection of `like`. With `classname` in `keys` it is an entity |
| `solid(low, high, texture, inside)` | a box; `inside=True`: a room |
| `hull_faces(rings, texture, inward, caps)` | a tunnel through rings of points |
| `split(poly, axis, at)`, `within(poly, low, high)` | |
| `point(name, at, keys, like)`, `lamp(...)`, `drop(name)`, `place(o, at)` | |
| `Area(name).air(points)` | is it open there in the original? For looking whether a place is free |

`say(...)` prints. A `assert` for everything that is searched by its place: then a change of the layout cannot break it silently.

## What often goes wrong

- **Maps that were pulled apart**: what both have twice is only found where it lies in the same place. After moving a map look for
  doubles by hand: doors, lamps, monsters, sounds of the shared room. Gaps in a corridor that was made longer are closed with walls
  by `gives`: look into it from both ends.
- **A map that does not load**: the reason is printed after "stuck" (`Host_Error`...), the whole log is next to the pictures.

- **Scripted walks of monsters** begin and end at names. If the scene of map 2 waited until the player "arrived" there
  (`trigger_auto`, `info_player_start`), it now starts at the wrong time: the converter makes a trigger at the crossing for
  `trigger_auto`. Look at each of these.
- **A level change that only a trigger starts** (`gates` says so) is a jump. If the two places are one place, it is not needed;
  if they are not, it becomes a teleport or a scene.
- **Sky**: a map must not be seen through the sky of another. Sky faces that stand in the open have to go. Sky and the invisible
  barriers are also as solid as a wall: `build` opens them where somebody who walks in a neighbour would run into them ("opened sky
  of ... in ..."), and `check` lists what is left. It finds out from the original map where somebody can walk, jump and fall to.
- **Monsters in the ground**: those that stand a little in the ground or a wall step out by themselves, 18 units up and 8 to the side
  at most.
- **Textures**: when two original maps had different settings for one texture, `build` gives each area its own version by itself.
- **Monsters behind the crossing** wake up earlier than before, because the map is loaded at once.
- **The same name twice**: the second map's get `_<map>` added, everywhere they are used.

Without the current of the dive or other new game code a walk can fail in the live game: `MEGA_CODE=<worktree>` uses the build of
that worktree.

`check` takes three minutes and more: run it in the background, and `build`, `pairs` or a single walk (`walks NAME WALK`) while working.

A big map can have about 7,500 objects, 3,300 of them with a shape, and 220 groups of switched lamps. At one place 4,096 objects and
8,192 pieces of geometry can be seen. Until `world.vis` is made (a minute or two after the first start) only what is near is shown.

`python tools/mega.py nav <map>` finds out where monsters can walk ([navmeshes](navmesh.md)); `bake` does it, too, and so does the first start.

## Trees and forest edges

The forest edges grow as they did in each single map, without the trees that were removed there in the editor. If an edge of one map
reaches into a place of its neighbour, remove those trees with circles (x, y, radius in the coordinates of the mega map) in
`.workspace/mapsrc/<name>/<name>.trees.json`; `"more"` means that they are added to those of the single maps:

    { "version": 1, "more": true, "forestErase": [ [ -6, -2668, 60 ] ] }

`mega.py` puts the file into its test folders and the playable copy; for the real game it belongs into `rt/scenes/<name>/`.

## Do the scenes still work?

`python tools/scenes_test.py <name> [area ...]` touches every trigger and presses every button of the original maps and of the mega map, each on
a fresh map and without a window, and compares what follows: fired names, played scenes, spawned and dead monsters, moved things. A map takes one
to ten minutes; the report is `work/maps/<name>/scenes.txt`. Try some again with `--only they49:12,15`. Each difference has to be mended or explained in
`notes.md`. Names that one map calls but only its neighbour has are renamed by the converter since 24 December; `build` again to have that.

Test folders are removed when nobody used them for three hours.
