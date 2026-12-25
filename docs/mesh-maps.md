# Maps made in Blender

A map can be a `.glb` file instead of a compiled `.bsp`. There is no compiler and nothing to calculate before you can
walk around in it.

1. Build the map in Blender, in metres. A player is 1.83 m high, a door about 1.2 x 2.8 m.
2. Export it: File > Export > glTF 2.0, Format **glTF Binary**, and under Include switch on **Custom Properties** and
   **Punctual Lights**. Save it as `HungerRedux/maps/<name>/world.glb`.
3. Type `map <name>` in the console. After another export type it again.

If there is also a `maps/<name>.bsp`, the `.glb` wins. The original maps work as before.
They can be [converted](converting-maps.md) to be edited and extended in Blender, and [joined](joining-maps.md) there.

`tools/mesh-map-room.py` makes a room with one of everything below. To look at it in Blender, run the script in the
Scripting tab, or import `tools/regress-room.glb`.

## What the objects are

Every mesh is a part of the solid world, unless it or a parent has the custom property `classname`. Such an object is
an entity, as in the Half-Life map editors, and its other custom properties are the keys. (Object properties > Custom
Properties > New, then the gear to set the name and type.)

| You want | In Blender |
| --- | --- |
| Something the player only sees: grass, cables | Custom property `solid` = 0 |
| Player start, monster, item | An empty with `classname`, for example `monster_zombie`. Its front is -Y, as for characters |
| Door | A mesh with `classname` = `func_door`, and `angle` for the direction, `speed`, `wait` |
| Trigger | A closed box with `classname` = `trigger_once` and `target`, material `trigger` |
| Water | A closed box with `classname` = `func_water`, and a material whose name starts with `!` |
| Ladder | A box around the rungs with `classname` = `func_ladder`, material `trigger`. The rungs need `solid` = 0 |
| Crate to push | A mesh with `classname` = `func_pushable` |
| Lamp, spot, sun | Blender's own lights. More custom properties are possible: `targetname`, `style` |
| Sky and other settings of the map | An empty with `classname` = `worldspawn`, or custom properties of the **scene**: `skyname`, `message`, `MaxRange` |
| A current under water | Empties with `classname` = `info_current`, each with `target` = the `targetname` of the next one, `speed` (units per second there) and `radius` (how far from the line it reaches). Whoever swims into it is carried along; the view turns with the bends. More than 220 is faster than a player can swim |
| Another weather in a place | A weather zone, made in F10: see [converting maps](converting-maps.md) |
| Another weather at a moment of the story | A closed box with `classname` = `trigger_weather`, see [converting maps](converting-maps.md) |

- The keys are the same as in the old editors, so everything that works in the campaign works here, with
  [Lua scripts](lua-scripting.md), too: `maps/<name>/script.lua`.
- Meshes below a parent with a `classname` belong to it. A door can consist of several objects.
- A moving object turns around its origin in Blender.
- Copies called `name.001` are fine. Names of objects don't matter to the game.

## Lights

Export with the lighting mode **Standard**, which is Blender's default.

| Light | In the game |
| --- | --- |
| Point or spot, 40 W | As bright as a common lamp of the campaign (`_light` 70). A big hall needs 400 W and more |
| Sun, strength 1 | Bright daylight (`_light` 25). The campaign has 14 to 45 |

The F10 editor shows these lights, too. Looking changes nothing, but **the first change there saves all lights of the map**
to `rt/scenes/<map>/<map>.gltf`. From then on the game uses that file, and lights you move in Blender no longer matter. To
go back to Blender's lights, delete the file.

Lamps flicker and are switched like those of the campaign: `style` 1 to 12 are the known patterns (10 is a broken tube). With
`targetname` and a `style` of 32 to 254 (not 63) a trigger turns them on and off. Every group of lamps needs a number of its own.

What can be seen from where is worked out in the background, too, in 10 to 30 seconds, and saved as `world.vis` next to the
map. From then on things that nobody can see are not drawn, monsters far away sleep, and lamps in other rooms cost nothing.
Doors count as open. `vis_test` in the console checks it, `sv_novis 1` switches it off.

Where monsters can walk is found out in the same way and saved as `world.nav`: no nodes are needed. `nav_show 2` in the console
shows it, see [navmeshes](navmesh.md).

Indirect light is baked in the background when a map is loaded for the first time, and again after changes. After changes with
F10 use **Rebake lightmap** there.

A custom property `_light` on the light (`red green blue brightness`) sets the value of the game directly.

## Materials

The color image of the material (PNG or JPEG) is used, or the plain base color.

| Name | Meaning |
| --- | --- |
| Name of a texture of the game | Gets the roughness, metalness and relief that the game has for it. Without an image the texture is taken from the `.wad` files |
| `sky` | The sky is seen here. Not needed in a map with a sun: there you see the sky wherever nothing is |
| `clip` | Invisible, stops players and monsters, not bullets |
| `null` | Invisible and solid |
| `trigger` | Invisible, for the volumes of triggers and ladders |
| `!name` | A liquid |
| `{name` | A picture with holes: fences, leaves |

Only the first 15 letters of a name count.

## Collision

- Everything collides with the triangles that you see. Both sides of a triangle are solid.
- Surfaces are drawn from the front only: look at Face Orientation in Blender, blue is the front.
- Players and monsters walk up slopes of up to 45 degrees and steps of up to 18 units (0.46 m).
- Monsters and crates are as big as they are, not one of three sizes as in a `.bsp`.
- Small details cost little, but make movement bumpy: give them `solid` = 0 and put a simple `clip` box around them.

For walls and slopes the player is round, on flat ground square. This comes close to how Half-Life feels, where the
map compiler cuts the corners. On the original maps, `-meshcollision` on the command line switches to this kind of
collision, to compare the two.

## Size

Positions can go 131072 units (3.3 km) from the middle in every direction. The limit is one number in
`shared/world_size.h`. It also holds for `.bsp` maps, whose limit was 4096 units.

The map is handed to the graphics card once, when it starts. Only water, sky, moving textures and entities are sent in
every frame. So the number of triangles hardly matters for the speed. Measured on open landscapes, with nothing else in
them (960 x 540, so the numbers show the cost of the map and not of the picture):

| Triangles | Loading | The graphics card needs | A frame takes |
| --- | --- | --- | --- |
| 19,180 | 0.03 s | 2.6 ms | 7 ms, the 144 Hz limit |
| 103,200 | 0.13 s | 2.6 ms | 7 ms, the 144 Hz limit |
| 393,160 | 0.45 s | 2.5 ms | 7 ms, the 144 Hz limit |

The largest map of the campaign has 25,000 triangles. The renderer has room for 4 million corners in one map: more than
a million triangles. Entities with a mesh are still sent every frame, so make big things that never move a part of the
world.

Faces that meet at less than 40 degrees are shaded smoothly, as on the original maps. `smoothNormalsAngle` in
`textures.json` changes that for a material; 0 keeps every face flat. The normals from Blender are not used yet.

## Changing it in the game

F10, *Map building*: move whole areas, connect openings, close holes. See [map-editor.md](map-editor.md).

## What is missing

This is a prototype. These are planned for step 6 of the [roadmap](modernization-roadmap.md):

- **Classic graphics** (`rt_classic 1`) are black: that mode only shows lightmaps, and these maps have none.
- **Paths for monsters.** They walk straight to where they want to go and around small obstacles. There is no
  navigation mesh. Node entities work, as in the original maps.
- `func_water` moves ragdolls and corpses like air.

## How it works

| File | Job |
| --- | --- |
| `engine/engine/common/mesh_map.c` | Turns the `.glb` into a BSP2 file in memory: one leaf, no hulls. All code that reads maps goes on working |
| `engine/engine/common/mesh_trace.c` | Collision with triangles, in a tree of boxes |
| `engine/engine/common/gltf.c` | Reading glTF, shared with characters |
| `engine/ref/gl/gl_rsurf.c`, `RT_ProvideMapGeometry` | Hands the map to the renderer, once |
| `rtgl1/Source/MapGeometry.h`, `Scene.cpp` | Keeps it, and builds it again after changes in F10 or `textures.json` |
| `shared/world_size.h` | The size of the world |

`python tools/regress.py room` walks through the test room, once in the middle of the world and once 20000 units away.
