# Asset browser: progress

Branch `assets`, worktree `work/assets-src`. How it works: [map-editor.md](map-editor.md), section Things.

## Done

1. **Library**: `tools/assets.py make` writes 549 assets from `tools/assets.txt` to `work/assets-library` (never commit that folder:
   it has parts of the mod in it).
2. **Placing** in the engine, with undo, saved games and `map_edit` commands.
3. **Window** *Things* in F10 with pictures, search, categories, own files, saving from the map.
4. `regress.py edit` tests it, `map-editor.md` describes it.

## To do when it is merged

- Copy `work/assets-library` to `HungerRedux/assets` and add it to the content repository.
- Engine, `ref_gl` and `RayTracedGL1` belong together: `ref_interface_t`, `RgLightExtraInfo` and `map_edit.h` have new fields at the end.
- `map.json` is written as format 2 as soon as something is placed. Older builds don't read that.

## Open

- The light of a broken lamp stays on.
- 13 lamps have a guessed light, because none was near them in the original maps.
- Moving textures stand still on things.
- Lights and trees that were placed with F10 still don't move with their area. Those of things do.
