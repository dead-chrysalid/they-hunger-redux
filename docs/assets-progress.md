# Asset browser: progress

Branch `assets`, worktree `work/assets-src`. What is wished: [map-migration-plan.md](map-migration-plan.md), section Asset browser.

## Done

1. **Library**: `tools/assets.py make` writes 549 assets from `tools/assets.txt` to `work/assets-library` (never commit that folder:
   it has parts of the mod in it). `find` makes pictures of everything small in the maps, `sheet` of the finished library.

## Next

2. Engine: `mesh_asset.c` (reads the library), placing in `mesh_edit.c`, `map_edit` commands.
3. Window in F10, `regress.py edit`, documentation.

## Design

- An asset is `assets/<category>/<name>.glb` (shape, origin in the middle at the bottom, its front to +X), `.json` (class, keys, lights) and `.png`.
- `map.json` gets a list `props`: asset, place in its zone, turn, own keys, and a number `slot` for those that are entities, so that a
  saved game finds the same model again.
- World assets go into the spare faces, like tunnels. Entities use spare models, like the water of tunnels. New textures are added
  to the map while it runs.
- Lights of assets are apart from the lights of F10: a flag in `RgLightExtraInfo`.
