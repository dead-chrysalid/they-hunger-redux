# Scenes made by scripts

`tools/scenes` builds whole scenes from code: the map, the models, the sounds and the script. The first one is the
opening ride (`map ride`).

| File | Makes |
| --- | --- |
| `kit.py` | Shapes, pixel textures and the model exporter that the others use |
| `car.py` | The car, its interior, the driver's arms and all animations |
| `ride.py` | The road, forest, tunnel, houses, lake, lamps, trees, weather and the title |
| `roadside.py` | What stands beside the road, the painted ground, the landing and the dam |
| `ride.lua` | What happens, and when |
| `sounds.py` | Engine, starter, gear, wipers, thumps, scratches, the strike |
| `car_sounds.py` | The engine, starter, key, lever and button, worked out from how the real ones make their noise |
| `river.py` | Puts the big map that begins in the river next to the ride, and a game folder that starts with the ride |
| `look.py` | Pictures of places and moments, or how long their frames take. The window stays hidden |
| `listen.py` | A picture of sounds, to compare them with recordings |
| `stage.py` | A game folder of its own to try the scene in |

## Building the ride

From the root of the worktree, `../beginning-scene` being the folder for what is generated. One after the other: they write
to the same lists.

```powershell
python tools/scenes/car.py ../beginning-scene
python tools/scenes/ride.py ../editor ../beginning-scene
python tools/scenes/sounds.py ../beginning-scene
python tools/scenes/river.py ../beginning-scene ride --bake
python tools/mega.py build ep1start
python tools/mega.py bake ep1start
python tools/scenes/river.py ../beginning-scene ep1start
python tools/scenes/river.py ../beginning-scene ep1start --play beginning-try
```

The last line makes `work/beginning-try`, a game folder where a new game starts with the ride and leads into episode one.
Everything else in there is a link to the real game, whose files stay as they are. Never delete such a folder with `rm -rf`:
remove the links first (`mega.clear`).

What is generated uses textures of the mod and belongs to the private content repository, never into this one.

## Changing it

- **When something happens:** `ride.lua`. It reloads while the game runs. `AT` has the marks along the road, in units
  from the start; they come from `ride.py`.
- **Trying one part:** with `sv_cheats 1`, `script_run drive("car", "road", 290, 0, AT.crab) start("crab")` goes
  straight there.
- **Where something stands:** `ride.py`. Places are given as distance along the road and distance beside it (left is
  positive), so the road can be bent without moving everything. Baked light is made again at the next start.
