# Libraries in this repository

Plain copies, unchanged, at the commits below. To update one, replace the folder
and change its line here. Each folder has its own licence file.

| Folder | Source | Commit |
| --- | --- | --- |
| `engine/3rdparty/opus/opus` | https://github.com/xiph/opus | `997fdf54e781ae1c04dee42018f35388a04fe483` |
| `engine/3rdparty/vorbis` | https://github.com/xiph/vorbis and https://github.com/xiph/ogg, only what decoding needs | 1.3.7 and 1.3.5 |
| `mainui/miniutl` | https://github.com/FWGS/miniutl | `67c8c226c451f32ee3c98b94e04f8966092b70d3` |
| `rtgl1/Source/cgltf` | https://github.com/sultim-t/cgltf | `f9567ab0f4ea441acc1a39d025834c82c0afa60b` |
| `rtgl1/Source/fmt` | https://github.com/fmtlib/fmt | `a33701196adfad74917046096bf5a2aa0ab0bb50` |
| `rtgl1/Source/glaze` | https://github.com/stephenberry/glaze | `bdbc8cff9a0f88950c307656343b849fc20c91f6` |
| `rtgl1/Source/glfw` | https://github.com/glfw/glfw | `dd8a678a66f1967372e5a5e3deac41ebf65ee127` |
| `rtgl1/Source/imgui` | https://github.com/ocornut/imgui | `375ae5dce46fca73838832dac1e3bd0f3b4727f5` |
| `rtgl1/Source/nanorange` | https://github.com/tcbrindle/NanoRange | `bf32251d65673fe170d602777c087786c529ead8` |
| `sdk/external/lua` | https://www.lua.org/ftp/lua-5.4.9.tar.gz | 5.4.9, SHA-256 `2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6` |

Bullet, cgltf for the engine and other libraries came with the engine; see
`engine/THIRD_PARTY_NOTICES.md`. The former submodules for platforms this project
does not build (gl4es, nanogl, gl-wes-v2, vgui_support, xash-extras) and for the
renderer's sample program (glm, a second glfw) are gone.

Lua is only the part a map script may use: without the programs, and without the
libraries for files, processes, modules and debugging. `hunger_lua_config.h` is ours.
Its licence is at the end of `src/lua.h`.

SDL2, FidelityFX, NRD and SHARC are not here. They go into `dependencies/`, see
`docs/BUILDING.md`.
