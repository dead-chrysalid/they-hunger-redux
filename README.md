# They Hunger Redux

A ray-traced version of the Half-Life mod They Hunger, built on Sultim's Xash RT engine and RayTracedGL1.

The engine, game code, renderer and menu are in `engine/`, `sdk/`, `rtgl1/` and `mainui/`. See [how the repository is organised](docs/monorepo.md).

## Build

Windows x64. Install the prerequisites in the [build guide](docs/BUILDING.md), then run:

```powershell
git clone https://github.com/dead-chrysalid/they-hunger-redux.git
cd they-hunger-redux
powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 build
```

Maps, models, textures, and sounds are distributed separately. **ModDB download: forthcoming.**

To assemble and run the build with an existing mod installation, see [Run](docs/BUILDING.md#run).

## Credits

They Hunger's original team, Valve, the Xash3D/FWGS contributors, Sultim Tsyrendashiev, and the They Hunger Redux contributors. See [credits](CREDITS.md) and [component licenses](LICENSES.md).
