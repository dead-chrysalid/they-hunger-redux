# Enemy asset pipeline

Builds the `.glb` files of the fatty, executioner, dog and mosquito from the
original `.mdl` files. Needs Python 3.11 with numpy and Pillow.

```
python build.py                    # all of them, into the content repository
python build.py dog --out DIR      # one, somewhere else
python review.py dog out.png --clips run,leap --view 35,8/90,5
python sounds.py                   # axe swings, wing loop, the dog's voice, the fatty's charge
```

`review.py` draws a contact sheet without starting the game. Copy the built
files to the runtime's `HungerRedux/models/characters/enemies` (sounds:
`HungerRedux/sound`) to use them there.

| File | Contents |
| --- | --- |
| `fatty.py`, `executioner.py`, `dog.py`, `mosquito.py` | One enemy each: `build()` cleans the mesh and rigs it, `animate()` makes the clips, `finish()` cuts the gore parts and sets hull, springs and controllers |
| `source.py`, `legacy.py` | Read the original models and the animations worth keeping |
| `rig.py`, `humanoid.py` | Skeleton, IK, clip helpers; the shared two-legged rig, with fingers for hands modelled flat |
| `meshops.py`, `gore.py` | Welding, weights, subdivision, wound directions; body parts, stumps and caps |
| `glb.py` | Writes the file and its settings |
| `blender_test.py` | Not an enemy: exports a plain creature from Blender to test the loader |

The originals are in the content repository, under
`.workspace/modelsrc/mobs/source`. Do not edit the `.glb` files by hand: change
the script and build again. The format is described in the engine's
`Documentation/skeletal-animation.md`.
