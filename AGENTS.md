# They Still Hunger SDK contract

- The project root is `D:\Modding\theyhunger\They Still Hunger`; resolve paths from its `project.json`.
- Start new work with the root `tools\StillHunger.ps1 new` command. Develop in matching feature worktrees, then finish by merging intended work into local `master` or explicitly record why it remains experimental.
- Keep `engine\cdll_int.h` compatible with the engine copy. `CLDLL_INTERFACE_VERSION` is 10 and the paired renderer uses `REF_API_VERSION` 4.
- A valid x64 SDK build contains both `client_amd64.dll` and `einar_amd64.dll`. Never stage or release only one.
- Builds are build-only by default. Never configure CMake or a post-build action to write into production.
- Stage and smoke-test only through the project command. Agents may launch project-owned feature, preprod, and production runtimes, but must never terminate or control a process they did not start.
- Preserve unrelated user content. Completed feature branches and worktrees must be consolidated into local `master` or explicitly retained at handoff.
