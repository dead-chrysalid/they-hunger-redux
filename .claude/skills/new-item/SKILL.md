---
name: new-item
description: Add an item, pickup, key item or weapon to They Hunger Redux, or change its icon, turning inventory picture, pickup rule, sprint pose or registration. Use it whenever something the player can pick up, carry or hold is created or repaired, also as a part of a puzzle or a map.
---

# Adding an item or a weapon

Do not write an item or a weapon by hand. In the code folder you work in (`work/<name>-src`):

1. Read `docs/adding-items.md`.
2. Put the models in place, then call the generator:
   - `python tools/new_item.py item <key> --name "..." --about "..." --model file.glb`
   - `python tools/new_item.py weapon <key> --like tnt|molotov|luger|fireaxe|... --name "..." --about "..."`
3. Look at the pictures it made (`gfx/inventory/<key>.png` and `<key>_spin.png`). Wrong way round: `python tools/new_item.py icon <key> --rot x,y,z`.
4. Write only what is special about it.
5. Build with `Feature.ps1 build -NoDeploy -Components sdk,rtgl1`.
6. `python tools/new_item.py check` has to say "nothing missing".
7. In the game: step on it (it must stay), take it with the use key, open the inventory, run with it in the hand (`cl_sprintpose_freeze 1`), save and load.

If something about items has to be done by hand that every item needs, put it into the generator, the table or the check, not into the one item.
