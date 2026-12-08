# Build on Windows

## Requirements

- Git for Windows.
- Visual Studio 2022 or Build Tools 2022 with Desktop development with C++, v143, and a Windows SDK.
- CMake, CTest, and Python 3 available in your shell.
- Vulkan SDK, with `VULKAN_SDK` set.
- [SDL2 2.0.14 development package for Visual C++](https://www.libsdl.org/release/SDL2-devel-2.0.14-VC.zip). Extract its contents into `dependencies/SDL2_VC`, so that `include/SDL.h` and `lib/x64/SDL2.dll` exist there.
- [AMD FidelityFX SDK v2.4.0](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/archive/refs/tags/v2.4.0.zip) (FSR 4 upscaling and frame generation). Extract it into `dependencies/FidelityFX-SDK-v2.4.0`.
- [NVIDIA NRD v4.18.0](https://github.com/NVIDIA-RTX/NRD) (ReLAX denoiser): `git clone --recursive --branch v4.18.0 https://github.com/NVIDIA-RTX/NRD.git dependencies/NRD-v4.18.0`. `build-code` builds it on first use (static NRD, `NRI.dll`).
- [NVIDIA SHaRC v1.6.5.0](https://github.com/NVIDIA-RTX/SHARC) (radiance cache, shader headers only): `git clone --branch v1.6.5.0 https://github.com/NVIDIA-RTX/SHARC.git dependencies/SHARC-v1.6.5.0`.

## Build

```powershell
git clone https://github.com/dead-chrysalid/they-hunger-redux.git
cd they-hunger-redux
.\tools\StillHunger.cmd sources
# Extract SDL2 and the FidelityFX SDK, and clone NRD and SHaRC, into dependencies/ before building.
.\tools\StillHunger.cmd build-code
```

`sources` downloads the matching component revisions and dependencies. `build-code` builds Windows x64 Release binaries, compiles shaders, and runs tests. DLSS is disabled; AMD FSR 4 (upscaling, frame generation), NVIDIA NRD and NVIDIA SHaRC are included. The runtime ships their redistributables (`amd_fidelityfx_*_vk.dll`, `NRI.dll`) and licenses under `licenses/`.

| Output | Directory |
| --- | --- |
| Launcher, engine, filesystem, renderer bridge, menu | `repos/engine/x64/Release/` |
| RayTracedGL1 DLL and library | `repos/rtgl1/Build/x64-Release/` |
| Renderer shaders | `repos/rtgl1/Build/x64-Release/shaders/` |
| Client DLL | `repos/sdk/build/cl_dll/Release/` |
| Server DLL | `repos/sdk/build/dlls/Release/` |

Build logs are in `.state/publication-build`. To play, use the matching ModDB release's resources; they are not included in the source repositories.

## Run

Assemble the build with an extracted mod release or existing installation:

```powershell
.\tools\StillHunger.cmd assemble -Resources "D:\Games\They Hunger Redux"
.\work\play\StartGame.cmd
```

This creates `work/play` with the resources, matching binaries, and compiled shaders. The resource installation stays untouched. Use `-Output work/play-2` to create another copy; existing output folders are never overwritten.
