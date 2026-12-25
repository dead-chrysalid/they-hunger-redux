# Original maps in Blender

`tools/bsp-to-glb.py` turns a map of the campaign into a [map for Blender](mesh-maps.md). It takes a few seconds and
doesn't change the original.

```powershell
python tools/bsp-to-glb.py they4                    # makes the map they4x
python tools/bsp-to-glb.py they4 --name churchyard  # makes the map churchyard
```

Play it with `map they4x`. To edit it, import `HungerRedux/maps/they4x/world.glb` into an empty Blender scene and export
it to the same place, with **Custom Properties** and **Punctual Lights** switched on.

A map that exists is only replaced with `--force`, because it may have your changes. The names of original maps are not
allowed: F10 would save into their scene files.

The first time a map is loaded, its indirect light is baked in the background. That takes about ten seconds, while the light
gets better as you watch, and is saved in `rt/scenes/<map>/`. It happens again by itself when walls or lights change.

## What is in the file

| In Blender | What it is |
| --- | --- |
| `world` | Walls and floors as one mesh, objects from the scene file, and `invisible walls` (material `clip`) |
| `water` | The water of the world, as `func_water` with a closed surface |
| `brush entities`, `triggers` | Doors, breakable things, triggers. Their keys are custom properties |
| `monsters`, `items`, `sounds`, `paths`, `entities` | Empties |
| `lights`, `light switches` | The lights as last saved with F10. A switch is what a trigger turns on and off, it has the `style` of its lights |
| `settings of they4` | Sky, title and other keys of the world. `looklike` is the map whose weather and settings are used |
| `plants of they4` | The trees and forest edges of that map grow here. They move and turn with this object |
| `texture frames` | Keeps the other pictures of animated textures in the file. Leave it where it is |

`pickups/<map>.txt` and `mapfixes/<map>.txt` are part of the converted map: items are objects, the content of a crate is its
key `loot` (`loot_easy` on easy). `skill` = `easy` or `normal` on any entity means that it is only there on that.

Lights have three more properties: `_radius` is the size of the lamp in game units, `_fill` = 1 marks a light that only
brightens the area, `_volumetric` = 1 the one that is seen in the fog.

## Weather zones

A joined map has the weather, sky and sun of each of its areas in `rt/scenes/<map>/<map>.zones.json`. A zone is a name, a weather,
a sun of its own if it needs one, and one or more boxes. Only the place of the camera decides: outside of all boxes the nearest
one counts, and at a border the two go over into each other within `blend` units. A box inside another zone's box wins.

- **F10, weather window, "Weather zones of this map"**: see where you are, make a zone around you, change its weather, sun and boxes.
  It is saved when you let go of a slider, and the game takes over changes of the file at once.
- `mega.py build` makes the file from the layout (`tools/weather_zones.py`). To keep changes made in F10, copy the file to
  `mapsrc/<map>/zones.json`: that one is then used as it is.
- The baked light holds the sky and the sun of each zone. Bake again after changing a sun or a border.
- **Passages** (`links` in the file, made from the old level changes): two zones mix over `blend` units only near a passage between them,
  fully up to 1,200 units from it and not at all from 2,000. Elsewhere there is rock between them, and nobody hears the rain next door.
  A zone without any passage, such as one made in F10, mixes with every neighbour.
- **Rain, wind, lightning and thunder belong to the zone.** A script only adds single flashes that are part of a scene, never a loop.
- While light is baked, sky and sun are those of the zone whose turn it is. Rain, wind and thunder stay those of the player.
- A `trigger_weather`, a script or the preview in F10 goes before the zones for as long as it is in force.

## Weather that changes by a trigger

A trigger with `classname` = `trigger_weather` goes over to another weather when the player touches it. If the player turns
around and touches the trigger of the first place, it goes back from where it is.

| Key | Meaning |
| --- | --- |
| `weather` | A map, for what F10 has set for it, or a weather such as `fog`. Empty: the map's own |
| `skyname` | That map's sky name, for maps whose weather goes by it |
| `fade` | Seconds. 12 if it is not set, 0 for at once: after a teleport, for example |

It can also be fired by its `targetname`. Saved games remember it.

The converter puts one at every level change whose other side is the same place, with the weather of the map behind it. It
sleeps as long as there is a `trigger_changelevel` around it, and works once you delete that. Level changes that jump (a new
episode, a ride) get none; there the two maps have no wall in common.

F10 shows and changes the weather of the place where you are. Behind a trigger with `weather` = `they5` that is the entry of
`they5`, so the original map changes, too.

## Several maps as one

```powershell
python tools/bsp-to-glb.py they4 they5 --join church
```

makes the map `church`: walk from one into the other, without loading. More than two work, too. The first map has the player
start, the sun and the sky settings. The maps have to be next to each other: at least one level change of each shows the same
place as another one of them. Three to four seconds are needed for each map, plus some for each pair.

What happens to the parts:

- **Walls**: every place comes from one of the maps. Where they are the same, one goes over into the other. Where they differ,
  the one gets it whose player comes closest. End walls behind a level change disappear.
- **Things that are there twice** stay once: the door and the crate that both maps have at the crossing.
- **Names** that two maps use for different things get the map's name behind them, `bulb1_they5`, with everything that mentions
  them.
- **Lamps that are switched or flicker** use numbers, the light styles. Each map gets its own. There are 223 for one map, the
  tool says so from 200 on.
- **`trigger_auto`**, which starts something when a map is loaded, waits until the player comes into that part.
- **Weather** fades at the places where the level changes were.
- **Level changes** to maps that are not joined stay. If two joined maps have another way between them that doesn't fit into
  the space, it becomes a teleport that keeps position and view: `trigger_teleport` with `landmark`, the name of an entity
  here, and `target`, that of the same place there.

With `--whole` nothing is cut: the maps are in the right place, with their names, lamps, weather and ways between them put in
order, but every wall is still there.

For maps that are kept, put them together by hand: [joining maps](joining-maps.md) starts from a Blender project in which each
map is complete and can be moved.

The tool prints what it did, and where the maps are in each other's way. Look at those places: there a wall of one map stands in
the other. In Blender the objects have the names of their maps, so that you can change them there.

## What is different

- **Light**: the same lamps, and indirect light baked in the same way, but not from the same file. Small differences are possible.
- **Sky**: its surface is solid. In a `.bsp` one can get into the sky blocks above a map.
- **Collision**: shots hit the same place. Players and monsters stop where they did in about 97 of 100 cases, else a few
  units earlier or later, mostly at edges and slopes.
- **Level changes**: leaving `they4x` for `they5` works. `they5` leads back to the original `they4`.
- **Paths**: node entities are kept, and the game builds the paths when the map starts for the first time.
- Editing trees with F10 saves all of them for this map. After that they no longer follow the `plants of ...` objects.
