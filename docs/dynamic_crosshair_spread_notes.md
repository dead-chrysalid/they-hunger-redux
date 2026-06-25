# Dynamic Crosshair and Weapon Spread Notes

## Purpose

This note exists so future work on the They Hunger dynamic crosshair and spread system
does not need to rediscover the same architecture decisions and pitfalls.

## High-Level Design

The system is intentionally split like this:

- Server/game DLL:
  - owns the authoritative spread used for each shot
  - sends the final spread value for fired shots to the client event path
  - does **not** need complex client/server synchronization because this is a single-player mod
- Client DLL:
  - owns the HUD crosshair drawing
  - predicts spread locally using the same shared math
  - updates the HUD directly from local state plus fired-shot notifications

Shared spread math lives in:

- [weapon_spread_shared.h](/D:/Modding/theyhunger/hlsdk-portable/game_shared/weapon_spread_shared.h)

## Main Files

- Shared spread rules:
  - [weapon_spread_shared.h](/D:/Modding/theyhunger/hlsdk-portable/game_shared/weapon_spread_shared.h)
- Server-side weapon spread runtime:
  - [weapons.h](/D:/Modding/theyhunger/hlsdk-portable/dlls/weapons.h)
  - [weapons.cpp](/D:/Modding/theyhunger/hlsdk-portable/dlls/weapons.cpp)
- Client HUD crosshair and local spread tracking:
  - [ammo.cpp](/D:/Modding/theyhunger/hlsdk-portable/cl_dll/ammo.cpp)
  - [hud.h](/D:/Modding/theyhunger/hlsdk-portable/cl_dll/hud.h)
  - [hud_redraw.cpp](/D:/Modding/theyhunger/hlsdk-portable/cl_dll/hud_redraw.cpp)
- Client event hookup for shot spread:
  - [ev_hldm.cpp](/D:/Modding/theyhunger/hlsdk-portable/cl_dll/ev_hldm.cpp)

## Crosshair Architecture

- The old sprite crosshairs were removed for normal guns.
- The new crosshair is drawn manually as 4 bars that expand and contract from real spread.
- Scoped sprite overlays are still used for:
  - Crossbow while zoomed
  - Sniper while zoomed
  - TFC Sniper while zoomed
- The dynamic crosshair is drawn in the final HUD overlay pass, not in the normal ammo draw pass.
  This avoids it being hidden by pickup history or weapon menu state.

Important detail:

- The dynamic bar sizing uses a stable reference FOV for visual consistency.
- Scope/ADS state detection uses the raw target FOV, not the smoothed render FOV.
  This makes crosshair state switch immediately when ADS is released.

## Spread Model

Each weapon can define:

- `minSpread`
- `maxSpread`
- `focusRate`
- `shotSpreadAdd`
- a sprint max-spread percentage modifier
- state modifiers for ADS

The intended rules are:

- spread naturally recovers toward the current state's minimum at `focusRate`
- shot kick cannot push spread past the current state's max
- sprint increases max spread by a percentage of the weapon's hipfire `maxSpread`
- sprint disables normal spread recovery and instead grows spread toward the sprint max
- ADS can change min/max/focus/shot-kick
- state transitions should feel smooth, not snap abruptly

Important detail:

- State-adjusted min/max must act on the live spread value, not just the final displayed value.
- If spread is temporarily above a new state's max after a state change, let it decay down smoothly.
  Do not clamp it down instantly, or the crosshair will visibly snap.

## Runtime Spread Cvars

Spread tuning defaults still live in `weapon_spread_shared.h`, but every current spread knob
is exposed at runtime with matching server/client cvars named:

- `cl_spread_<weapon>_min`
- `cl_spread_<weapon>_max`
- `cl_spread_<weapon>_focus`
- `cl_spread_<weapon>_shot_add`
- `cl_spread_<weapon>_sprint_max_add_frac`
- `cl_spread_<weapon>_ads_min_add`
- `cl_spread_<weapon>_ads_max_add`
- `cl_spread_<weapon>_ads_focus_add`
- `cl_spread_<weapon>_ads_shot_add`
- `cl_spread_<weapon>_enabled`

Weapon names are `glock`, `python`, `mp5`, `crossbow`, `shotgun`, `ap9`, `sniper`,
`tfcsniper`, `taurus`, and `chaingun`.

The server cvars control authoritative bullet spread. The client cvars control local HUD
prediction, so keep both sides aligned when testing outside a single-player/listen-server flow.

## Runtime State and the Save/Load Crash

This was the most important pitfall.

Early versions stored server spread runtime directly inside `CBasePlayerWeapon`.
That looked harmless, but in practice it correlated with a nasty Xash teardown/load crash:

- loading a save while already in a map crashed
- quitting from an active map crashed
- loading the same save from the main menu was fine

The working fix was:

- keep spread runtime **out of weapon entity private data**
- store it in a separate runtime table keyed by player index
- reset that runtime table on server activate/deactivate

Current implementation:

- runtime spread state is external in [weapons.cpp](/D:/Modding/theyhunger/hlsdk-portable/dlls/weapons.cpp)
- `CBasePlayerWeapon` no longer stores spread runtime members

If save/load crashes ever reappear, check this area first.

## Rendering Pitfall: "Slow" Crosshair Updates

Another easy trap:

- the spread value can update every frame
- but if bar positions are rounded to integer pixels too early, movement looks like it updates only a few times per second

The fix was subpixel-style drawing:

- split brightness between neighboring pixels instead of snapping bar positions immediately

Also note:

- Half-Life/Xash additive blending makes manually drawn HUD elements look dim unless they get enough overdraw
- the crosshair renderer intentionally redraws rectangles multiple times to restore solid-looking brightness

## Practical Rules for Future Changes

- Keep HUD/crosshair logic client-side.
- Keep real shot spread authoritative on the server.
- Keep spread math shared in `game_shared`.
- Avoid putting nonessential runtime spread state into weapon entity private data.
- If scoped weapons flicker on ADS release, inspect raw FOV vs smoothed FOV usage first.
- If the crosshair disappears behind HUD elements, check where it is drawn in the HUD pipeline before touching weapon logic.
- If the crosshair looks "steppy", inspect pixel quantization before assuming update frequency is wrong.

## Suggested Retest Areas After Future Changes

- hipfire vs ADS on Glock, Python, Taurus, Shotgun
- sustained fire on AP9, MP5, Chaingun
- Crossbow/Sniper/TFC Sniper scope enter/exit behavior
- save/load from inside a running level
- quitting from an active level
