# Building new places: the kit, quick tries, checks

For whoever builds maps by script. `tools/blender/kit.py` has the shapes, `mapsrc/kitsheet/sheet.py` in the private content repository uses each of
them once (`python tools/mega.py build kitsheet`; do that again after a change in the kit).

## The way

1. **Sketch.** Block the place out with `block`, `wall`, `land` and the entities that matter, build it, and make a floor plan: `python tools/mega.py plan
   <map> <name of the place>`. Neon gets the plan and a few lines about the idea and says yes or no before anything is built in detail.
2. **A script** beside the layout, named in `layout.json`: `"places": [{"file": "corridor.py", "areas": ["they12"]}]`. It begins with
   `begin('corridor', 'they12')`. Its own pictures lie in `pictures/`, things from the library can be used by name.
3. **Quick:** `python tools/mega.py quick episode1 they12` builds only that area with the new places in it, as `episode1quick`, in 10 to 25 s.
4. **Look:** once `python tools/mega.py open episode1quick` in the background: a hidden game that stays open (it closes after 7 minutes without work and counts
   as one of the two test windows). Then `python tools/mega.py look episode1quick NAME x,y,z,yaw,pitch ... [-- console commands]` loads the newest build and
   takes photos, in 3 s. With `visibility` and light of a quick try, not the baked light.
5. **Read the CHECK lines** of every build. They need no game: rays from all places the player can stand on, crossing and floating things, pictures that jump
   or are stretched, monsters without room, buttons without movement, names nobody has, lamps that are too strong or have no fixture, blocked ways.
   `way(...)` tells where the player walks, `fine(a, b)` that two things may go into each other.
6. The full map: `build`, `walks`, `bake`, `play`. What Neon changed with F10 stays: it is found again by name and place, so **keep names** when something is built again.

## Rules

- **Names:** each thing its own. A name in the plural ("swamp drums") is taken apart into single things, so that F10 can move them one by one. Ground, walls, sky, banks,
  water, channel, passage, strip stay whole and cannot be moved.
- **Style:** straight, pointed, like Half-Life. Columns have six or eight sides. No zombies before the church of `they4`, except as a distant outline.
- **Units:** 1 unit = 2.54 cm. x east, y north, z up. `with here(at, yaw):` gives a group its own zero, so nothing has to be counted again when it moves.
- **Player:** 32 wide, 72 high (36 ducked), eyes at 64. Steps up to 18, slopes up to 45 degrees, jumps 45 high. Doors 48 to 60 wide, 96 high. `test_place` wants the floor + 36.
- **Monsters:** on flat ground only, 1 to 2 above it, 24 free on all sides. On slopes they step on the spot, with their eyes under water they see nobody on land.
- **Textures:** 1 pixel per unit. `skin`, `cliff` and `tunnel` lay one picture over all corners. Both sides visible: `both`, `card`; two faces on the same points become one.
- **Materials that glow by themselves:** `nm_glass5` and `sw_fuse`. `nm_metal2` is bright metal, `nm_metal5` dark, `nm_metal8` rusty.
- **Light:** use the kinds of `light(kind, ...)`: glimmer, candle, oil, warning, bulb, tube, yard, emergency, landmark, fill. A `fill` has no visible source and makes nothing brighter than it
  should be; the mean brightness of a photo is about 65 in `they4`, 45 to 70 in the gorge, 15 to 20 on the ride.
- **Scripts of a place:** a `multi_manager` has 16 targets at most. A sound without a loop needs a name. A `trigger_multiple` needs something that switches it off.
- **Sky** must end above every roof, tunnels lie outside of it.

## Shapes

| | |
| --- | --- |
| Faces | `face quad skin picture both card` |
| Solids | `beam block prism ring boulder pipe cable turned` |
| Buildings | `wall` (with doors, windows, frames) `gable stairs ramp railing fence door_faces sign walkway` |
| Land | `land cliff tunnel opening with_hole water sky inset inside_line` |
| Old walls | `cut_walls(lo, hi)` takes a box out, also a turned one; `find(kind, area, at)` |
| Objects | `put` (solid) `show` (not solid) `thing entity brush trigger turning sound` |
| Lamps | `light oil_lamp bulb tube yard_lamp`, with `switch='name'` a trigger turns them on and off |
| Where | `here world stand floor_at is_free scatter` |
| Trees | `tree` (drawn by the renderer, [trees.md](trees.md)), `cut_trees` makes room |
| Checks | `way fine` |
