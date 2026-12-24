# Fire and molotov: state of the work

Branch `fire`, folder `work/fire-src`, game to try `work/fire-try/StartGame.cmd`. The guide is `fire.md`.

## Done

- Volumetric flames, smoke, sparks and hot air in the renderer; light on the surroundings; scorch on models.
- Fire on the server: spreads, burns out, scorch and fuel on the ground, burning things and enemies.
- Neon played it: "very good, works as expected". Changed after that: the burning dead no longer run about, they walk
  slower and keep attacking. Only the living panic.
- Molotov with a glass bottle, sloshing liquid and a burning rag; sounds, icons, world model.
- Test map `firetest`, folder to play, guide.

## Tested in the game

- Puddle, grass and wood burn and spread; crates break in the fire; bodies burn, run, die and stay scorched
  (`monster_zombie` and `monster_th_dog`).
- Burning `monster_zombie`: 45.2 units a second on the ground, 45.3 in the animation (72.5 unburnt); reaches the player
  and hits. `monster_th_executioner`: 165 units a second times 0.625, attacks. `monster_scientist` panics.
- Saved in the middle of a fire: 53 places and 3 bodies burning before, 56 and 3 a tenth of a second after loading, same picture.
- Rain: 32 burning places became 5 in four seconds. Water puts out the burning player.
- The barrel in the garage explodes in the flames, the block in the `func_fire_zone` does not catch fire, the button
  switches the fire in the bin off.
- The bottle from three directions, standing still, moving sideways, lit and thrown.
- `regress.py --built script`: no differences.

## Not tested

- The sounds: all tests are silent. Somebody has to listen.
- A severed limb of a scorched body, the inventory with the molotov, a change of level during a fire.
- The big maps with the list of flammable textures: whether something burns that should not.
- The whole of `regress.py`.

## Known limits

- Fire is not seen in mirrors and water. Burnt grass stays standing on black ground.
- Flames on moving bodies do not look for walls. In third person the hand holds a crowbar.
- The liquid ripples but has no foam.

## Open questions

- Which maps have molotovs, how many, and what they replace: no `pickups/<map>.txt` was changed.
- `docs/balance.md` does not know the molotov yet (24 places of fuel, 10 damage a second in it, 11 for who burns).

## Old files with changes

| File | Why |
|---|---|
| `engine/ref/gl/gl_opengl.c`, `gl_rmain.c`, `gl_rmisc.c`, `gl_studio.c`, `ref_gl.vcxproj`, `exports.txt` | start, frame, new map; scorch and flames of a model; liquid instead of its mesh; tinted glass |
| `rtgl1/Include/RTGL1/RTGL1.h`, `RTGL1.cpp`, `VulkanDevice*`, `ShaderManager.cpp`, `CMakeLists.txt` | `rgProvideFire`, the new pass, `scorch` at the end of `RgMeshPrimitiveInfo`, flag `TINTED_GLASS` |
| `rtgl1/Source/Generated/*`, `VertexCollector.cpp`, `GeomInfoManager.cpp`, `Structs.h`, `VertexData.inl`, `HitInfo.inl`, `RaygenPrimary.inl` | scorch and tinted glass in the shaders |
| `sdk/dlls/cbase.*`, `client.cpp`, `game.cpp`, `player.cpp`, `monsters.cpp`, `combat.cpp`, `zombie.cpp`, `weapons.*`, `CMakeLists.txt` | key `flammable`, frame, commands, messages, panic, blasts light fuel, limbs keep their scorch, new weapon |
| `sdk/cl_dll/hud.cpp`, `entity.cpp`, `CMakeLists.txt`, `sdk/game_shared/inventory_shared.h` | messages, frame, the bottle in the inventory |
| `tools/viewmodels/edits.py` | finds `molotov.py` |

`tools/Feature.ps1` came with a commit from `assets` that was asked for.

## To merge

1. Merge `fire`. Two files conflict, both only by neighbouring lines; keep both sides:
   `sdk/dlls/CMakeLists.txt` with `assets` (this branch adds `fire.cpp` and `molotov.cpp`) and
   `engine/ref/gl/ref_gl.vcxproj` with `speed` (this branch adds `gl_fire.c` and `gl_liquid.c`).
   `beginning`, `ride` and `swamp` merge without conflicts (tried with `git merge-tree` on 2026-12-24).
    `Generated/*` is what the generator writes: after conflicts run `GenerateShaderCommon.py`
   again. The free flag `GEOM_INST_FLAG_RESERVED_4` is used now.
2. Build all of `rtgl1`, `engine`, `sdk` and copy them together. `RgMeshPrimitiveInfo` grew: an old `ref_gl.dll` and a
   new `RayTracedGL1.dll` do not fit together.
3. Copy these 24 files from the content repository (branch `mobs`) into the live game. All are new there except
   `sprites/hud.json`, which only gets the entry `weapon_molotov`:

   ```
   HungerRedux/fire_materials.txt
   HungerRedux/gfx/inventory/molotov.png
   HungerRedux/gfx/inventory/molotov_spin.png
   HungerRedux/models/weapons/view/v_molotov.mdl
   HungerRedux/models/weapons/world/w_molotov.mdl
   HungerRedux/sound/fire/bottle_break1.wav
   HungerRedux/sound/fire/bottle_break2.wav
   HungerRedux/sound/fire/hiss1.wav
   HungerRedux/sound/fire/ignite1.wav
   HungerRedux/sound/fire/ignite2.wav
   HungerRedux/sound/fire/loop_body.wav
   HungerRedux/sound/fire/loop_large.wav
   HungerRedux/sound/fire/loop_small.wav
   HungerRedux/sound/fire/rag_light.wav
   HungerRedux/sound/fire/scream_human1.wav
   HungerRedux/sound/fire/scream_human2.wav
   HungerRedux/sound/fire/scream_human3.wav
   HungerRedux/sound/fire/scream_zombie1.wav
   HungerRedux/sound/fire/scream_zombie2.wav
   HungerRedux/sound/fire/scream_zombie3.wav
   HungerRedux/sprites/HUD/weapons/molotov.png
   HungerRedux/sprites/fx/fuel.png
   HungerRedux/sprites/fx/scorch.png
   HungerRedux/sprites/hud.json
   ```

4. `python tools/regress.py --built` completely.
