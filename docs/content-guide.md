# Making content: read this first

For everybody who builds a place, a scene, a puzzle, an item or a monster. Neon corrected and approved these rules on 2026-12-25.

Sections 1 and 2 are **suggestions**, not a checklist. Do not fixate on single points unless Neon asks for something explicitly: your own
ideas are welcome. Sections 3 to 5 are **rules**. What Neon says in the task goes before everything here.

## 1. Look

- Straight, angular Half-Life shapes with hard corners. Round only where it is natural: trees, columns, bottles.
- Low-poly, PSX-like props, no smooth modern ones.
- Dark, moody nights with expressive, purposeful light. Few lamps, each with a visible source, but always enough light to see where to
  go. Lights without a source (`fill`): not many, just enough to see.
- The ground makes sense, and nothing floats, clips or looks one-sided.

## 2. Gameplay

- Everything one uses reacts visibly: levers move, doors take kicks. Interactivity is good.
- Be careful with sound sources: do not overdo loud or overlapping ones.
- Tough enemies, scarce ammo and healing, as in Resident Evil.
- Hints come from light, sound and signs. Text on the screen is fine sometimes, but only when a sound, a flicker or another smart way
  cannot say it.

## 3. What there is already: use it, do not build it again

| You need | Use | Guide |
| --- | --- | --- |
| Rain, wind, lightning, thunder, fog, sun | Weather zones. A script only adds single flashes that belong to a scene | [converting-maps.md](converting-maps.md) |
| An item or a weapon | `python tools/new_item.py`, never by hand | [adding-items.md](adding-items.md) |
| A place for a key item, a lever, a lock that waits for something | `func_itemslot`, `func_lever` | the comment in `sdk/dlls/puzzle.cpp`, example in [swamp-progress.md](swamp-progress.md) |
| Walls, tunnels, stairs, fences, signs, lamps | The kit, `tools/blender/kit.py` | [map-kit.md](map-kit.md) |
| Furniture, crates, lamps and other props | The library, `HungerRedux/assets`: `put`, `show` and `thing` in the kit, *things* in F10 | [map-editor.md](map-editor.md) |
| Trees | `th_tree`: `tree(...)` in the kit | [trees.md](trees.md) |
| Events, timing, conditions | Lua, `script.lua` of the map. It is saved with the game by itself | [lua-scripting.md](lua-scripting.md) |
| Cutscenes, things that move along, a seat for the player, driving | `cine_actor`, `seat`, `glide`, `drive` | [lua-scripting.md](lua-scripting.md), [scenes.md](scenes.md) |
| Monsters that find their way | Navmeshes, made by themselves. No nodes needed | [navmesh.md](navmesh.md) |
| Fire, things that burn, fuel | The fire system and `fire_materials.txt` | [fire.md](fire.md) |
| Echo, muffling behind walls, variants of a sound | The sound system and `sound/sound.json` | [sound.md](sound.md) |
| How much ammo and healing | The balance plan | [balance.md](balance.md), [balance-pickups.md](balance-pickups.md) |
| Light that is baked | `mega.py bake` | [lighting.md](lighting.md), [mega-maps.md](mega-maps.md) |

Not in the list? Search the code and `docs/` before you write something new.

## 4. Do not

- Do not script what a system does already. **Example:** the gorge had a thunder loop of its own in its script. It did not know where the
  player was, so the thunder went on in the swamp. The storm belonged in the weather zone. Scripts are for moments that happen once,
  like the flash when the gate opens.
- If a system lacks something, extend it for everybody. No private copy, no special case for one place.
- Do not undo what Neon changed in F10, and do not touch places outside of the task. Keep the names of objects when you build again,
  the changes are found by name.
- No game assets (maps, models, sounds, pictures) in the public repository. They belong in the private content repository.

## 5. The way

1. **Sketch.** A floor plan (`mega.py plan`) and a few lines about the idea. Neon says yes or no before it is built in detail.
2. **Build only that section** with quick previews (`mega.py quick`, `open`, `look`), and repair what the CHECK lines find.
3. **Walk through it once** with real key presses, not with fired events. Also try to do nothing, to leave early by another way, and to
   save and load in the middle.
4. **Few tests**, then a copy for Neon to play. Say honestly what was not tested, sounds most of all: tests are silent, nobody has heard
   them. Neon's reports (key `T`) lie in `HungerRedux/reports` of the folder they played in.
