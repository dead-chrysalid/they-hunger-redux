# Scenes made by scripts

`tools/scenes` builds whole scenes from code: the map, the models, the sounds and the script. The first one is the
opening ride (`map ride`).

| File | Makes |
| --- | --- |
| `kit.py` | Shapes, pixel textures and the model exporter that the others use |
| `car.py` | The car, its interior, the driver's arms and all animations |
| `ride.py` | The road, forest, tunnel, houses, lake, lamps, trees, weather and the title |
| `ride.lua` | What happens, and when |
| `sounds.py` | Engine, starter, gear, wipers, thumps, scratches, the strike |
| `stage.py` | A game folder of its own to try the scene in |

## Building the ride

From the root of the worktree, `../ride-scene` being the folder for what is generated:

```powershell
python tools/scenes/car.py ../ride-scene
python tools/scenes/ride.py ../mesh-maps ../ride-scene
python tools/scenes/sounds.py ../ride-scene
python tools/scenes/stage.py ../mesh-maps ../ride ../ride-scene --config
```

The last line makes `work/ride`, a game folder with the scene in it. Everything else in there is a link to the real
game, whose files stay as they are. Never delete such a folder with `rm -rf`: remove the links first.

What is generated uses textures of the mod and belongs to the private content repository, never into this one.

## Changing it

- **When something happens:** `ride.lua`. It reloads while the game runs. `AT` has the marks along the road, in units
  from the start; they come from `ride.py`.
- **Trying one part:** with `sv_cheats 1`, `script_run drive("car", "road", 290, 0, AT.crab) start("crab")` goes
  straight there.
- **Where something stands:** `ride.py`. Places are given as distance along the road and distance beside it (left is
  positive), so the road can be bent without moving everything. Baked light is made again at the next start.
