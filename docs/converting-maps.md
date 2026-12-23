# Original maps in Blender

`tools/bsp-to-glb.py` turns a map of the campaign into a [map for Blender](mesh-maps.md). It takes a few seconds and
doesn't change the original.

```powershell
python tools/bsp-to-glb.py they4                    # makes the map they4x
python tools/bsp-to-glb.py they4 --name churchyard  # makes the map churchyard
```

Play it with `map they4x`. To edit it, import `HungerRedux/maps/they4x/world.glb` into an empty Blender scene and export
it to the same place, with **Custom Properties** and **Punctual Lights** switched on.

A map that exists is only replaced with `--force`, because it may have your changes. To let a converted map take the place
of the original in the campaign, give its folder the original's name: a `.glb` wins over a `.bsp`.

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

## Weather that changes on the way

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

## Joining two maps

1. Convert both, and import both into one scene.
2. Both have an `info_landmark` with the same `targetname` where they meet. Move all top objects of the second map by the
   difference between the two.
3. Delete the two `trigger_changelevel` between them. The two `trigger_weather` stay.
4. Delete what is there twice around the crossing, and the walls that close one map off where the other goes on.
5. Keep one `settings of ...` and one `info_player_start`. The first one counts, the game warns about others.
6. **Look for names that both maps use.** A button that fires `door1` opens both of them. Rename one with everything that
   mentions it.

Identical materials (`name` and `name.001`) become one again in the game.

## What is different

- **Light**: there is no baked light, all indirect light is ray traced. Compare dark corners.
- **Sky**: its surface is solid. In a `.bsp` one can get into the sky blocks above a map.
- **Collision**: shots hit the same place. Players and monsters stop where they did in about 97 of 100 cases, else a few
  units earlier or later, mostly at edges and slopes.
- **Level changes**: leaving `they4x` for `they5` works. `they5` leads back to the original `they4`.
- **Paths**: node entities are kept, and the game builds the paths when the map starts for the first time.
- Editing trees with F10 saves all of them for this map. After that they no longer follow the `plants of ...` objects.
