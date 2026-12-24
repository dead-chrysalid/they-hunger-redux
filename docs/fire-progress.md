# Fire and molotov: state of the work

Branch `fire`, folder `work/fire-src`, game to try `work/fire-try`. The guide is `fire.md`.

## Done

- Volumetric flames, smoke, sparks and hot air in the renderer; light on the surroundings; scorch on models.
- Fire on the server: spreads, burns out, scorch and fuel on the ground, burning things and enemies, panic. It is saved.
- Molotov with a glass bottle, sloshing liquid and a burning rag; sounds, icon, world model.
- Test map `firetest` from `tools/fire/room.py`, tests with `tools/fire/try.py`.

## Open

- After loading a game: compare the numbers once more. Rain and water: checked only in part.
- The flame of the rag stands beside the rag in the hand.
- The cost at 3440x1440 is not measured. `docs/fire.md` is not written.
- "Mesh primitive ... already exists" for the player's model: find out whether it comes from this branch.

## Next step

Fix the flame of the rag, test save, rain and water again, measure, write the guide.
