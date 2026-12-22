# Build on Windows

## Requirements

- Git for Windows.
- Visual Studio 2022 or Build Tools 2022 with Desktop development with C++, v143, and a Windows SDK.
- CMake, CTest, and Python 3 available in your shell.
- Vulkan SDK, with `VULKAN_SDK` set.
- [SDL2 2.0.14 development package for Visual C++](https://www.libsdl.org/release/SDL2-devel-2.0.14-VC.zip). Extract its contents into `dependencies/SDL2_VC`, so that `include/SDL.h` and `lib/x64/SDL2.dll` exist there.
- [AMD FidelityFX SDK v2.4.0](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/archive/refs/tags/v2.4.0.zip) (FSR 4 upscaling and frame generation). Extract it into `dependencies/FidelityFX-SDK-v2.4.0`.
- [NVIDIA NRD v4.18.0](https://github.com/NVIDIA-RTX/NRD) (ReLAX denoiser): `git clone --recursive --branch v4.18.0 https://github.com/NVIDIA-RTX/NRD.git dependencies/NRD-v4.18.0`. Build it as a static library, together with `NRI.dll`.
- [NVIDIA SHaRC v1.6.5.0](https://github.com/NVIDIA-RTX/SHARC) (radiance cache, shader headers only): `git clone --branch v1.6.5.0 https://github.com/NVIDIA-RTX/SHARC.git dependencies/SHARC-v1.6.5.0`.

## Build

```powershell
git clone https://github.com/dead-chrysalid/they-hunger-redux.git
cd they-hunger-redux
# Put SDL2, the FidelityFX SDK, NRD and SHaRC into dependencies/ first.
powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 build
```

This builds Windows x64 Release binaries and the shaders in about two minutes. DLSS is disabled; AMD FSR 4 (upscaling, frame generation), NVIDIA NRD and NVIDIA SHaRC are included. NRD has to be built once beforehand, as a static library.

| Output | Directory |
| --- | --- |
| Engine | `engine/engine/x64/Release/xash.dll` |
| Renderer bridge | `engine/ref/gl/x64/Release/ref_gl.dll` |
| Renderer | `rtgl1/Build/x64-Release/Release/RayTracedGL1.dll` |
| Shaders | `rtgl1/Build/x64-Release/shaders/` |
| Menu | `mainui/x64/Release/menu.dll` |
| Client DLL | `sdk/build/cl_dll/Release/` |
| Server DLL | `sdk/build/dlls/Release/` |

To play, use the matching ModDB release's resources; they are not included in the source repository.

## Run

Copy the binaries into an installation of the mod: `xash.dll`, `ref_gl.dll`, `RayTracedGL1.dll` and `menu.dll` into `rt_bin`, the shaders into `rt/shaders`, and the last two DLLs into `HungerRedux/cl_dlls` and `HungerRedux/dlls`. During development `tools\Feature.ps1` does this, see [monorepo.md](monorepo.md).
