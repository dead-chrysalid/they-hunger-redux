# The map editor in the game

Changes maps while the game runs: move a whole area, connect two openings with a tunnel, close holes. It is a window of
F10. Single models and new rooms are made in Blender as before.

It works with maps that have a `world.glb`: from a [Blender project](joining-maps.md) or
[converted](converting-maps.md). Original `.bsp` maps can not be edited.

## Start

1. `map valley`, then F10, then `0`: the window *Map building*.
2. Once for each map: **Make it editable**. The map starts again. The original file is not touched.

| Key | |
| --- | --- |
| F10 | from building to walking, at the place where you are, and back |
| Tab | mouse for building, or flying |
| Ctrl+Z, Ctrl+Y | undo, redo. The last 200 steps, until the map is started again |
| Esc | select nothing, start over |
| Del | remove the point or the tunnel that is selected |
| 0 | open and close the window |

Everything is saved after each step. The text at the top of the picture says what a click would do.

## Connect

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
- Rooms from blocks, a list of things to place, lamps with light, and a check for problems come later.

## Files

`maps/<name>/source/` is what is edited. If it is there, the game uses it and not `world.glb`.

| File | |
| --- | --- |
| `base.glb` | the map from Blender. The editor never changes it |
| `map.json` | everything that was done in the game |
| `map.bak` | the same, one step before |

```json
{
	"format": 1,
	"zones": [
		{"name": "they3", "file": "base.glb", "root": "they3", "offset": [0, 0, 0]},
		{"name": "they5", "file": "base.glb", "root": "they5", "offset": [1884, 7896, -64]}
	],
	"ways": [],
	"patches": []
}
```

- **zones**: `file` is a `.glb` in the same folder, `root` the object in it that has the whole area below it. Without
  `root` it is the whole file. Several files can be put together this way. `offset` is in units of the game.
- **ways**: tunnels. Two ends, each with the outline of the opening, its textures and the walls that were taken away;
  the points between them, water and its height.
- **patches**: closed holes, with outline and textures.

Outlines are saved from the zone's own origin, so they move with it. Zones are kept apart so that they can be loaded one
by one later. That is not done yet.

These are assets like the maps: they belong in the content repository, not in this one.

`map_edit export` writes everything as one `maps/<name>/world.glb`, which plays without the folder `source`.

## How it works

| | |
| --- | --- |
| `engine/engine/common/mesh_edit.c` | the document, undo, saving, the tools, the console command `map_edit` |
| `engine/engine/common/mesh_shape.c` | outlines, tunnels, patches: only geometry |
| `engine/engine/common/mesh_export.c` | `world.glb` |
| `engine/engine/server/sv_edit.c` | entities that move with their area, water |
| `rtgl1/Source/LiveEditorMap.cpp` | the window and the mouse. It sends the same commands that can be typed |
| `shared/map_edit.h` | what the engine tells the window |

A map that can be edited has some empty faces and models in reserve. A change writes into them, builds the collision of
the changed part again, moves entities, and hands the changed zones to the renderer, which gets them in every frame until
the light is made. A step takes about one millisecond in a map of 44,000 triangles. The first change of an area is slower, up to half a second: the picture is split for it.

`map_edit` alone in the console lists what there is. `python tools/regress.py edit` tests all of it.
