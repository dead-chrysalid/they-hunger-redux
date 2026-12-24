# Joining maps by hand

How several original maps become one big one, in Blender. `tools/bsp-to-glb.py --join` does it by itself and is good
for a quick look; for maps that are kept, this is the way.

Moving whole maps, tunnels between them and holes are quicker [in the game](map-editor.md). Both can be used for the same
map: what is done in the game is kept when `play` writes a new version from Blender.

1. `new`: a Blender project with the maps next to each other, each complete.
2. By hand: move the maps, open the walls, build what connects them.
3. `play`: the project becomes a map of the game, any time and as often as you like.
4. Then scripts, lamps, details.

```powershell
python they-hunger-redux/work/mesh-maps-src/tools/blender_map.py open valley
python they-hunger-redux/work/mesh-maps-src/tools/blender_map.py play valley
```

then `map valley` in the game. `play` uses the **saved** project: press Ctrl+S in Blender first. Blender can stay open.

`new NAME map map …` makes another project. The first map has the start of the game, the sun and the settings, so take
the one that is played first. An existing project is never replaced. Projects are in the private content repository,
`.workspace/mapsrc/<name>.blend`. Use `open` and not a double click when several versions of Blender are installed:
the project is made with the newest one, and an older one can lose things.

## What is in the project

Each map is a collection, with everything in it on one object with arrows that has the name of the map.

| Collection | What | At first |
| --- | --- | --- |
| `they3 world` | `they3 walls`: all walls, floors, ceilings | shown |
| `they3 brush entities`, `water` | doors, crates, glass, water | shown |
| `they3 monsters`, `items`, `lights`, `scene objects` | | shown |
| `they3 sky and invisible walls` | the box of sky around the map, and walls that only stop the player | hidden |
| `they3 triggers`, `paths`, `sounds`, `entities` | what makes scenes work | hidden |
| `they3 gates` | a ball where the level change was | shown |
| `ways between the maps` | a colored line between two balls that belong together. It follows when you move a map | shown |
| `notes (not in the game)` | put helpers and sketches here | shown |

The eye in the list at the top right shows or hides a collection. Hidden things are in the game all the same; to take
something out, delete it.

**One inch in Blender is one unit of the game.** The player is 32 wide and 72 high (36 when ducked) and steps up 18.
A corridor should be 64 wide and 96 high or more, a door 48 by 96.

## The few keys you need

| Key | |
| --- | --- |
| middle mouse, with Shift, wheel | turn, move, zoom the view |
| `.` on the number pad | go to what is selected. Do this first, the maps are big |
| Shift+`` ` `` | fly: W A S D, wheel for the speed, click to stop |
| Tab | in and out of editing the selected object |
| `1` `2` `3` while editing | corners, edges, faces |
| G, then X, Y or Z, then a number | move along one axis by so many inches: `G X 512 Enter` |
| E | extrude: pull a face forward, new walls follow |
| Ctrl+R | cut a corridor across, to bend it there |
| Alt+A, X, Ctrl+Z | select nothing, delete, undo |
| Shift+Tab | snapping on and off. It is set to corners |
| `/` on the number pad | show only what is selected, and back |

## Moving a map

Click the arrows object of the map, or its name in the list, and press G. Everything goes along. Only move maps, and
don't turn them: doors, monsters and lamps have their directions written in them. Turning is locked for that reason.
If a map has to be turned, that is a job for the tools.

## Connecting two openings

At a level change, both maps end behind it with a wall, often a black one. Example: `they3` to `they5` under water.

1. Select `they3 walls`, press Tab, then `3`. Fly into the tunnel and click the wall at its end.
2. Press E and pull it forward. Click, then E again for the next piece. After each piece you can move it sideways or
   up with G: this makes bends. Keep the pieces longer than wide and the bends gentle.
3. When the end is close to the other opening: Shift+Tab for snapping, `1`, and move the last corners one by one onto
   the corners of the other opening with G. They snap.
4. Delete the end wall that you pulled: `3`, click it, X, *Faces*. Tab.
5. Select `they5 walls`, Tab, `3`, click its end wall, X, *Faces*. Tab.

The new walls take the material of the wall they came from. If the texture is stretched: select the faces, U, *Cube
Projection*, and set *Cube Size* until it looks like the rest.

**Don't use *Bridge Edge Loops* for this.** Tried here, it twisted the tunnel and left a wall in the opening.

**Walls have one side.** They are seen from inside, and look through from outside; that is why you can look into the
rooms from above. If a new wall is only visible from the wrong side: select it while editing, Alt+N, *Flip*. In the
game a wall stops the player from both sides.

**Look at the sky, too.** Show `sky and invisible walls` of both maps when you are done. A tunnel must not go through
the sky of a map, or it is seen there from outside; delete sky faces that stand in the way.

**Water** is a closed box. A tunnel under water needs one around it that reaches into the water on both sides, material
`trigger`, with the properties of the other water. Leave it out if you like, it is a small job for the tools.

## The same place twice

Around a level change, both maps have the same corridor or yard. Decide which one stays, then delete the other: walls
by selecting faces (`C` paints a selection, L with *Delimit: Normal* takes a flat wall), and also the monsters, crates,
lamps and triggers there. Both maps are complete, so nothing is missing whichever you keep.

## Trying a place out

Shift+right click puts the 3D cursor on a surface. Save, then

```powershell
python they-hunger-redux/work/mesh-maps-src/tools/blender_map.py play valley --cursor
```

and the player starts there, without the opening scene. Without `--cursor` the start is the normal one again.
After a change, the game works out light and visibility anew for some time after loading.

## Good to know

- Names that several maps use got the name of their map: `bulb1` of `they5` is `bulb1_they5`, also where it is used.
- Weather triggers stand where the level changes were. Move them along if you move the passage.
- Everything about an object is under *Object Properties, Custom Properties*, with the keys of the old map editors.
- A plain door or crate can be copied with Shift+D. Its `targetname` is copied, too.
- The game takes 2048 objects at once (`max_edicts` in `gameinfo.txt`). `they2` to `they5` have about 1740.

## Tests

`python tools/regress.py blender` sends `they4` and `they5` through Blender and back, and compares the collision and
the entities with the originals. It needs Blender next to the workspace, or its path in the variable `BLENDER`.
