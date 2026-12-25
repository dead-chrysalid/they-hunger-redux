# The map editor in the game

Changes maps while the game runs: place things from a library, move a whole area, connect two openings with a tunnel, close holes. It is a window of
F10. Single models and new rooms are made in Blender as before.

It works with maps that have a `world.glb`: from a [Blender project](joining-maps.md) or
[converted](converting-maps.md). Original `.bsp` maps can not be edited.

## Start

1. `map episode1`, then F10, then `0`: the window *Map building*. It shows the library, or what is selected. Everything rare is behind *More*. Other windows of F10 are put aside while it is open.
2. Once for each map: **Make it editable**. The map starts again. The original file is not touched.

| Key | |
| --- | --- |
| F10 | from building to walking, at the place where you are, and back |
| Tab | mouse for building, or flying |
| Ctrl+Z, Ctrl+Y | undo, redo. The last 200 steps, until the map is started again |
| Esc | select nothing, start over |
| Del | remove the thing, the point or the tunnel that is selected |
| R, Shift+R | turn a thing by 90 or by 15 degrees |
| Ctrl+D | copy the selected thing |
| 0 | open and close the window |

Everything is saved after each step. The text at the top of the picture says what a click would do.

## What stands in the map

Click it: a lamp, a table, a crate, a tree, a monster. Pull an arrow to move it, a ring to turn it, or type numbers.

- **Shift+click** selects more, and all of them move together. *With what touches it* selects a desk with everything that is on it.
- Ctrl+D copies it, Del removes it. *Put it back* undoes all changes of this one. *More*, *What you changed* lists them, removed ones too.
- Walls, ground and water can not be taken, nor small things that the original map has as a part of its walls.
- What you change stays when the map is built again from Blender (`tools/map_edits.py`): it goes by the name of the object.
- **Trees** are such objects, too: [trees.md](trees.md). They follow when you let go.

## Things


Lamps, furniture, boxes, doors: about 550 things from the original maps, with pictures.

1. Click a picture. The thing hangs at the mouse and stands on floors, against walls or under the ceiling.
2. R turns it. Click puts it down, and the next one hangs at the mouse. Esc stops.
3. Click a thing that was placed: pull it by its arrows, turn, copy or delete it, or *Move with the mouse*.

*Steps of* is the grid, the search looks at names, the words below it are the categories.

- **Lamps** bring their light. The slider of a selected lamp makes it brighter or darker; 0 switches it off.
- **What breaks, opens or can be pushed** does that here, too. *Settings of the entity* has its keys, for example
  `health`, or `targetname` for a script. Everything else is part of the map: solid, and it can not be moved in the game.
- A thing belongs to the area it stands in, and moves with it.

*More*, **Add your own model** takes a model of yours into the library, with a picture. Put it into `HungerRedux/assets/import`, or type
where it is. Its front looks to -Y in Blender. Lamps in it become its light. It gets its own textures. The file is
copied: to change the model, add it again with the same name.

*More*, **Save something of the map** makes a thing out of something that is already there. Click its parts (they get an outline), give it
a name and save. It works with things that are objects of their own, not with a piece of a wall.

## Connect

This, areas and holes are in *More*.

1. Point at the wall that closes a corridor. It gets a yellow outline. Click.
2. Tab, fly to the other opening, Tab, point at it, click. The tunnel is there.
3. F10 and walk through.

The walls at both ends are opened for it. The tunnel is closed all around, and its texture goes on from the first
opening. If there is water at one of the openings, it is filled up to there.

- **Bends**: click a `+` on the blue line. Then pull the new point by its arrows.
- **Water in it**: on or off, and how high it stands.
- **Walls like**: the first opening, the second, or half and half. *Take the texture of another wall*: then click one.
- **Remove the tunnel** closes the walls again.

Any flat wall can be clicked, not only the end of a corridor: then the whole wall is the opening. If a tunnel goes
through the sky of an area, the sky is cut open there.

## Move an area

Click something in the area and pull an arrow, or type numbers. Everything in it moves along: walls, water, doors,
monsters, lamps, triggers. Tunnels to it follow. *Steps of* is the grid.

You stay where you are. *Go there* brings you to the area.

## Holes

**Search the whole map** lists holes in walls and in water, the largest first. Click one to go there. **Close** fills it
with the texture around it. Look at the large ones before you use *Close all*: a missing wall may be an opening that
you want to connect.

Things that are only pushed into a wall or stand on the floor don't count. Cracks below 4 units are left out.

## Light

While you change things, the light is a preview: lamps and sun are right, indirect light is rougher. **Make light and
visibility** makes the real one, in the background. It is also made when the map is started the next time.

## Together with Blender

`blender_map.py play valley` writes a new version from Blender. If the map was edited in the game, that is done again
with the new version. The last version is kept as `base.bak.glb`.

- Move an area in the game **or** in Blender, not in both: the distances add up.
- Tunnels and closed holes belong to an area and stay at the same place in it. If you change that place in Blender,
  remove them in the game and make them again.
- The editor never writes into the Blender project.

## What it can not do yet

- Areas can not be turned.
- Lamps and trees that were placed with F10 stay where they are when their area is moved.
- Monsters find their way with a net of points that is made when the map starts. It does not know a new tunnel before.
- Games that were saved before a change have doors and monsters at the old places.
- Sounds of a place move after a restart of the map.
- A map has room for 256 things that break, open or can be pushed, and for 20,480 triangles of all others.
- Things only turn around the upright axis. Moving textures stand still on them.
- The light of a lamp stays on when somebody breaks the lamp.
- Rooms from blocks and a check for problems come later.

## Files

`maps/<name>/source/` is what is edited. If it is there, the game uses it and not `world.glb`.

| File | |
| --- | --- |
| `base.glb` | the map from Blender. The editor never changes it |
| `map.json` | everything that was done in the game |
| `map.bak` | the same, one step before |

```json
{
	"format": 2,
	"zones": [
		{"name": "they3", "file": "base.glb", "root": "they3", "offset": [0, 0, 0]},
		{"name": "they5", "file": "base.glb", "root": "they5", "offset": [1884, 7896, -64]}
	],
	"ways": [],
	"patches": [],
	"props": [
		{"asset": "lamps/sconce_red", "zone": "they3", "at": [120, -40, 72], "turn": 90, "keys": "lamp=1.5;"}
	]
}
```

- **zones**: `file` is a `.glb` in the same folder, `root` the object in it that has the whole area below it. Without
  `root` it is the whole file. Several files can be put together this way. `offset` is in units of the game.
- **ways**: tunnels. Two ends, each with the outline of the opening, its textures and the walls that were taken away;
  the points between them, water and its height.
- **patches**: closed holes, with outline and textures.

- **props**: things of the library. Only the name is saved: a change of the thing in the library is seen in every map. `slot`
  is for those that are entities, so that a saved game finds them again. A map without things is still written as format 1.

Outlines and things are saved from the zone's own origin, so they move with it. Zones are kept apart so that they can be loaded one
by one later. That is not done yet.

These are assets like the maps: they belong in the content repository, not in this one.

`map_edit export` writes everything as one `maps/<name>/world.glb`, which plays without the folder `source`. Things are in it as normal
objects and lamps; it does not need the library.

### The library

`HungerRedux/assets/<category>/<name>` with three files. The categories are the folders.

| File | |
| --- | --- |
| `.glb` | the shape. Its origin is in the middle at the bottom, its front is +X in the game (-Y in Blender) |
| `.json` | `class` (`world`, or an entity such as `func_breakable`), `on` (`floor`, `wall`, `ceiling`), `keys`, `lights`, size |
| `.png` | the picture. Without one the game draws it |

A `.glb` alone in one of the folders is enough: the game writes the rest.

`python tools/assets.py make` makes the library out of the original maps, by the list `tools/assets.txt`, in
`work/assets-library`. Copy it to `HungerRedux/assets`. `find` makes pictures of everything small in the maps, to look for more,
and `sheet` of the finished library. These files are parts of the mod: content repository, never this one.

## How it works

| | |
| --- | --- |
| `engine/engine/common/mesh_edit.c` | the document, undo, saving, the tools, the console command `map_edit` |
| `engine/engine/common/mesh_asset.c` | the library: reading, pictures, adding files |
| `engine/engine/common/mesh_shape.c` | outlines, tunnels, patches: only geometry |
| `engine/engine/common/mesh_export.c` | `world.glb` |
| `engine/engine/server/sv_edit.c` | entities that move with their area, water |
| `rtgl1/Source/LiveEditorMap.cpp` | the window and the mouse. It sends the same commands that can be typed |
| `shared/map_edit.h` | what the engine tells the window |

A map that can be edited has some empty faces and models in reserve. A change writes into them, builds the collision of
the changed part again, moves entities, and hands the changed zones to the renderer, which gets them in every frame until
the light is made. A step takes about one millisecond in a map of 44,000 triangles. The first change of an area is slower, up to half a second: the picture is split for it.

Commands for things. `<ray>` is six numbers, a point and a direction; `last` works as a number, too:

| `map_edit ...` | |
| --- | --- |
| `assets [search]` | list the library |
| `place <name>`, `at <ray> [grid]`, `turn <degrees>`, `put`, `cancel` | what the mouse does |
| `prop add <name> <x> <y> <z> [degrees]` | place it at once |
| `prop <n> turn <degrees>`, `copy`, `carry`, `delete`, `key <name> <value>` | change the thing with this number |
| `prop <n> move <x> <y> <z>`, then `done` | move it there |
| `import <file> <category/name> [floor, wall or ceiling]` | add a `.glb` |
| `take <ray> [more]`, `save <category/name> [floor, wall or ceiling]` | save something of the map |
| `status` | what is placed, with numbers |

Placing takes 1 millisecond in a small map, 9 in one of 43,000 triangles that has 300 things already. The library is read when the tool is
used for the first time, which takes 2 seconds.

`map_edit` alone in the console lists what there is. `python tools/regress.py edit` tests all of it.
