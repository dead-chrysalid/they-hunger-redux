# Scene lighting (hybrid renderer)

Scene lights live in `rt/scenes/<map>/<map>.gltf`. `extras.rt_editor_lights` is what the game and the F10
editor use: "Intensity" there is lumens. `KHR_lights_punctual` mirrors it (candela = lumens / 4π).
The baked lightmap (`<map>.lightmap`) is made from these lights, so rebake after changing them.

## Intensity levels

| Light | F10 intensity |
|---|---|
| lanterns, lamps, small bulbs | 60k – 100k |
| ceiling panels, tubes | up to 140k |
| indicators, EXIT signs | about 15k |
| fires, streetlights (set high on purpose) | the old value × 0.4 |
| fill lights (`ambient` 1, or floating more than 40 units from geometry), sun | unchanged |

`tools/lighting/lights.py normalize` applied this once, on 2026-12-16, to every map. It left alone
lights that had been retuned since the path-traced era (new, or with a changed intensity since content
commit `a04d276^`). `tools/lighting/state.json` records which maps were normalized and which lights were kept.

## Fixture lights

A *fixture* is a connected patch of a light texture in the BSP. Light textures are any texture whose name
contains `~` (the GoldSrc light-texture convention), plus the ones listed in `tools/lighting/fixtures.json`.
`lights.py fixtures --only <maps>` places one light per fixture (long tubes get one light every 128 units).
Each light is named `Fixture <texture> N`, so it shows up in F10 and can be tweaked there.
- **Class:** `lamp`, `panel`, `indicator` or `ember`, picked from the table, or by size when the texture isn't listed.
- **Intensity:** from the class, or overridden per texture in the table.
- **Color:** the average of the texture's bright texels.

The command also removes hand-placed lights that sit on a fixture. A removed light's light style (flicker,
switch) passes on to the fixture light that replaces it. Fixture lights edited in F10 survive a re-run.
`+a…` texture frames (a toggled light's "off" look) are grouped with their `+0…` frame and never get a light of their own.

Converted maps: they4, they17, they30a, they31.

## Baked emission

Emissive surfaces (`emissiveMult` in `rt/data/textures.json`) can also light the lightmap directly. Set
`"lightmapEmission": <scale>` for a map in `rt/data/scenes.json` (0 or missing: emitters only light after
a bounce, the old behaviour). This costs nothing at runtime: it is static, has no specular and isn't touched
by light styles. The live fixture light still provides the sharp shadows.

## Commands

```powershell
python tools\lighting\lights.py audit --only they4,they17
python tools\lighting\lights.py fixtures --only they4 --report fx.csv
.\tools\lighting\Bake-Lightmaps.ps1 -Runtime work\lighting -Maps they4,they17
.\tools\Bench.ps1 -Runtime work\lighting -Label x -Spots bench\spots-lighting.json
```

Defaults point at `work/lighting` (the test runtime). Copy changed scenes and lightmaps to `repos/content`
to keep them.
