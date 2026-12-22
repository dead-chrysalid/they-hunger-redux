# They Hunger Redux mainui contract

- The project root is `D:\Modding\theyhunger\They Hunger Redux`; resolve paths from its `project.json`.
- This repository owns the matching `menu.dll` source used by the engine gitlink.
- Start new work with the root `tools\StillHunger.cmd new` command. Mainui normally follows the engine feature branch and must be committed before updating the engine gitlink.
- A release must build `menu.dll` together with the complete engine runtime; never deploy it independently to production.
- Builds are build-only. Project automation stages feature, preprod, and production runtimes.
- Agents may launch project-owned runtimes for verification, but must never terminate or control a process they did not start.
- Consolidate completed feature work into local `master` or explicitly record why a branch is retained.
