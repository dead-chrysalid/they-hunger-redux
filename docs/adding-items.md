# Adding items and weapons

Always with `tools/new_item.py`. It writes the row in the table, registers everything and makes the pictures, so that nothing is forgotten.
`python tools/new_item.py check` says what is missing; a full run of `tools/regress.py` includes it.

## An item: something to pick up and use somewhere

```
python tools/new_item.py item crank --name "Crank handle" --about "It fits a winch." --model crank.glb
```

- In a map it is a `item_crank`. The player takes it with the use key, like every other item. `target` is fired when it is taken.
- The model is `models/items/crank.glb`, unless the entity has a `model`.
- **Never write a class of its own for an item**: a class that takes itself on touch is how the fuse came to be picked up by stepping on it.
- The place that wants it is a `func_itemslot` with `item` "crank" (`docs/swamp-progress.md`, "fuse").

## A weapon

```
python tools/new_item.py weapon smokebomb --like tnt --name "Smoke bomb" --about "..."
python tools/new_item.py weapon mauser --like luger --name "Mauser" --about "..."
```

- **`--like tnt` or `molotov`** (thrown): writes `sdk/dlls/smokebomb.cpp`, a working weapon. What it does when it lands is in `Land()`.
- **`--like luger`, `fireaxe`, ...** (guns and things to hit with): a new row in `g_Arsenal` (`weapon_arsenal.cpp`) with the numbers of that weapon. Change
  damage, speed, sounds and sequences there.
- Put `models/weapons/view/v_<key>.mdl` and `models/weapons/world/w_<key>.mdl` into `work/maps/extra/HungerRedux` **before** calling it. Without them it
  borrows the models of the other weapon; then change the paths later and call `icon` again.
- Try it: `sv_cheats 1`, `give weapon_<key>`. The sprint pose standing still: `cl_sprintpose_freeze 1`.

## What comes by itself from the row in the table

`sdk/game_shared/inventory_shared.h` is the only list. From it come: loading with the map, "give all" (`impulse 101`), the inventory, the lists of
pickups in F10. From the kind of thing: taken with the use key, the outline, falling to the ground. From the name of the view model: the sprint pose.
Everything that is no gun is held like the axes and the dynamite; guns have a place in `g_PoseWeapons` (`sdk/cl_dll/view.cpp`), which the tool fills in.

## Pictures

```
python tools/new_item.py icon crank [--roll -30] [--rot x,y,z] [--metal 0.3]
```

Renders the icon (256 x 256) and the turning picture from the model. The turning picture is always 32 frames of 256 pixels, 8 in a row; the inventory reads
exactly that, and any other sheet shows pieces of several frames. Look at the result before going on, and turn the model with `--rot` when it is upside down.

## Rules

- New rows go to the end of the table and of its `enum`: saved games know the numbers.
- A weapon that is lit, wound up or thrown calls `ShowInHand( TRUE )` as long as that lasts, and does not start while `m_fWasSprinting`. The template has both.
- Pictures and models are not for the public repository. They go to `work/maps/extra`, or to `files/` of a map in the content repository.
