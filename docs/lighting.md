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
| anything you set at 60k or less | unchanged |
| fill lights (`ambient` 1, or floating more than 40 units from geometry), sun | unchanged |

`tools/lighting/lights.py normalize` applied this once, on 2026-12-16, to every map. It left alone
lights that had been retuned since the path-traced era (new, or with a changed intensity since content
commit `a04d276^`). `tools/lighting/state.json` records which maps were normalized and which lights were kept.

## Fixture lights

A *fixture* is a connected patch of a light texture in the BSP. Light textures are any texture whose name
contains `~` (the GoldSrc light-texture convention), plus the ones listed in `tools/lighting/fixtures.json`.
`lights.py fixtures --only <maps>` gives each fixture one light (long tubes get one light every 128 units):

- **Your light wins.** A fixture that one of your point lights sits on keeps that light: its colour,
  intensity, style, radius and volumetric flag. Only its position moves onto the fixture, and only if the
  way there doesn't cross world solid; otherwise it stays where you put it. A second light of yours on the
  same fixture is left as it is.
- **Your spot lights are never touched.** A fixture with one of your spots counts as lit.
- **Fixtures nobody lit** get the class default (lamp 80k, panel 110k), and the texture's colour, if the
  class has `lightUnlit`. Indicators and embers stay dark and only glow through baked emission.

Fixture lights are recognised by the ids the tool recorded in `tools/lighting/state.json`, not by name:
F10 renames lights when it saves. A fixture light you edited in F10 survives a re-run.
`+a…` texture frames (a toggled light's "off" look) are grouped with their `+0…` frame and never get a light of their own.

Converted maps: they4, they17, they30a, they31.

## Which maps are baked

Maps without a `<map>.lightmap` use the flat `rt_hybrid_ambient` fill, and were tuned around it. Baking one
changes its look (often darker, closed spaces lose the even fill). The lighting work therefore only rebakes
maps that already had a lightmap. On 2026-12-17 the unbaked maps were they8, they12-15, they17, they19, they20,
they34, they36, they41, they42, they44-56 and thintro.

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

The bake runs with `sv_novis 1`. Without it, brush entities out of the player's view are missing
from the scene, and bake rays leak sky light through them.

Defaults point at `work/lighting` (the test runtime). Copy changed scenes and lightmaps to `repos/content`
to keep them.

## Rebuilding lights (2026-12-17)

```sh
python tools/lighting/lights.py remember                    # first: record your F10 edits since the last content commit
sh tools/lighting/Rebuild-Lights.sh work/inventory/rt/scenes [map,map]   # originals -> brightness -> fixtures -> your edits
```

- A fixture you lit: your light, centred on it, at the distance you hung it.
- A fixture you did not light: the light you used most on that texture on the same map, else on any
  other map. Textures you never lit anywhere get no light (`lightUnlit` is off in fixtures.json).
- Texture-attached lights in `rt/data/scenes/<map>/textures.json` with `lightEvenOnDynamic` are rebuilt
  every frame. When the texture is only on static geometry, the tool adds them to the static fixture
  lights (`attachedScale` 2100 lumens per `lightIntensity`, measured on they17) and switches the flag off.
  Textures on a train/vehicle, and `light3a` / `light6a` (car lights, `exclude`), are never touched.
- Your F10 edits are kept in state.json `edits`: deleted lights by position, changed values by id
  (followed onto the fixture light that replaced them).

## Fixture brightness in F10

Lights panel -> "Fixture brightness (this map)": one slider per fixture texture. Direct light changes
at once; on a map with a lightmap press "Rebake lightmap" for the bounce light (about 10 s, saved).
The values are stored in the map's glTF (`extras.rt_fixture_brightness`). `lights.py remember` copies
them into fixtures.json `brightness`, so a rebuild applies them again.

## Where a fixture's light goes (2026-12-17)

- Flat fixtures (panels, signs, tube faces): in front of the outermost face.
- Closed shapes (lamp cylinders, lanterns, cages), read from the geometry around them:
  - on a wall: out in front, away from the wall (`wallOffset`, 12 units), at mid height;
  - standing / hanging / free: inside if the lamp's surfaces let light through (additive or
    alpha-tested brush), otherwise just outside, on the side away from the mount.
- Embers (coal): the first rule (below the heap), it suits furnaces.
- A spot boxed in by geometry (light would reach nothing) is replaced by the most open spot
  around the fixture; a copied light that finds none is not placed.
- Pieces of one lamp of the same texture within `mergeGap` (10) are one fixture; tiny pieces
  (`minArea`, 4) are none. Fixture ids stay the same across these rules (merged pieces alias).
- Your lights move onto a fixture only up to `--max-move` (32) and never into a more boxed-in spot.
- A copied light needs a fixture at least a quarter the size of the ones you lit (no console dots).
- F10 deletions: of a fixture light, the fixture stays dark; of your own light next to a fixture
  light (a duplicate), the fixture light stays.
