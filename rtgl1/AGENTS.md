# They Still Hunger RayTracedGL1 contract

- The project root is `D:\Modding\theyhunger\They Still Hunger`; resolve paths from its `project.json`.
- This repository is the renderer used by the engine `ref_gl` path. Its canonical local branch is `master`, based on upstream `hl1`.
- Start new work with the root `tools\StillHunger.ps1 new` command and use the matching renderer worktree.
- Keep the exported renderer interface compatible with engine `REF_API_VERSION` 4. Rebuild generated shaders and editor tests for renderer changes.
- Builds are build-only. Never copy renderer binaries directly into production; project automation assembles complete isolated runtimes.
- Agents may launch project-owned feature, preprod, and production runtimes for verification, but must never terminate or control a process they did not start.
- Consolidate completed feature work into local `master` or explicitly record why a branch is retained.
