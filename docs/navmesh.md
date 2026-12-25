# Navmeshes: how monsters find their way

In a map from Blender (`world.glb`) monsters find their way by themselves. Nobody has to place nodes. Original `.bsp` maps keep their nodes.

The game finds out once where monsters can walk and saves it as `maps/<map>/world.nav`, next to `world.vis`. That takes 4 to 25 seconds in the
background when the file is missing, or when triangles or objects of the map have changed. `python tools/mega.py nav <map>` (or `bake`, together with
the light) does it beforehand without a window, into `work/maps/<map>/baked`; `play` and the test folders take it along.

## In the game

| Console | |
| --- | --- |
| `nav_show 1`, `2`, `3` | shows where small ones (headcrabs), people (zombies) and large ones (bulls, alien grunts) can walk; `0` is off |
| `nav_show_range 500`, `nav_show_brightness 1` | how far and how bright |
| `nav_use 0` | monsters use the nodes again, to compare. `1` is normal |
| `nav_drops 0` | nobody jumps down ledges |
| `nav_info` | how many ways were asked for, and how long that took |
| `nav_tell 1` | writes down every way that was not found, and why, and what a monster got stuck at |
| `nav_at 1 x y z`, `nav_who`, `nav_build` | the ground at a place; monsters after somebody and their ways; make the file again |

Colours, seen from the ground below you: **green** can come to you and go back, **blue** can only come (down a ledge), **orange** you could get there but
nobody comes back from it, **red** neither: a place that monsters do not reach. Doors count as open for this. A **yellow rim**: a door, a crate, a train or
a wall that can break stands there. Blue lines lead down ledges. White line: the way of the monster you look at; the text next to the crosshair says
what it does, whether it could get to you, and if not, what is in the way.

## What monsters can do

- Three sizes: 24 wide and 24 high, 32 and 72, 64 and 64. Steps up to 18 units, slopes up to 45 degrees.
- Down ledges: small 200, people 160, large 100 units. Never up again.
- Doors open for those who could always open doors (`bits_CAP_OPEN_DOORS`), as with nodes. Locked ones stay closed.
- Crates, broken walls, opened doors, trains and lifts change ways at once. Ground on a train or lift counts while it is where the map has it.
- Flying and swimming monsters do not use it, they move as before.
- Who does not get through steps exactly from place to place of the grid for a while, around everybody who stands in the way.
- Hiding and looking for a place to shoot from: nodes first, as before; where they have nothing, places of the navmesh.
- Nodes that say "look here" or "work here" stay useful for exactly that.

## How it is made

`engine/engine/common/nav_build.c`: a box of the size of the monster is put on the ground at every object of the map and takes steps of 16 units to all
four sides, by the same rules as the monsters (`sv_move.c`). Where it gets, monsters get. Places next to each other become rectangles, up to 24 by 24
places. Gaps that lie beside the grid are searched 4 and 8 units to the side. Doors, crates, trains and breakable walls are no obstacle here; the places
remember who stands in them. The format is in `shared/nav_file.h`; whoever changes it or the rules raises `NAV_VERSION`, then all files are made again.

`sdk/dlls/navmesh.cpp`: search over the rectangles (A*), the way pulled tight, eight points of it at a time in the route of the monster, as with nodes.
Nothing new is in saved games. `sdk/dlls/navtest.cpp` has the tests, `sdk/cl_dll/navdraw.cpp` the drawing.

## Tests

Without graphics; `MEGA_CODE=<worktree>` uses its build. Without a map: all five big ones.

```
python tools/nav_check.py slopes            steps on slopes that the engine refuses
python tools/nav_check.py ways              test walkers of all sizes between random places, with nodes and with the navmesh
python tools/nav_check.py hunt              real monsters after a player; --kind "monster_zombie crate" drops a crate on their way
python tools/nav_check.py hunt episode1 --region="-1000 -8300 2900 -4500"     only there (the swamp)
python tools/nav_check.py hunter "x y z x y z" map     one of them, step by step; --nodes for the old way
```
