# StillHunger project contract

- This repository is the game-code half of They Still Hunger. The matching Sultim RayTracedGL1 engine is `D:\Modding\theyhunger\xash-rt`.
- The live installation is `D:\Games\Xash3d`; the game token/folder is `StillHunger`.
- Keep durable game development on local branch `master`.
- Keep `engine\cdll_int.h` compatible with `xash-rt\engine\cdll_int.h`; the current client API is 10.
- Build both x64 game DLLs inside `build`: `cl_dll\Release\client_amd64.dll` and `dlls\Release\einar_amd64.dll`.
- Never configure CMake to link directly into the live game directory. Stage, hash, and deploy both DLLs only after both build successfully.
- Use the personal `$stillhunger-workspace` and `$hlsdk-build-deploy` skills for project routing and builds.
- Preserve unrelated dirty gameplay/model work.

