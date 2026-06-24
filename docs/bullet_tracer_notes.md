# Bullet tracer notes

## Current client tracer paths

The active singleplayer tracer tests enable visible tracers in the client event
shot path:

- `cl_dll/ev_hldm.cpp`: `EV_FireMP5` calls `EV_HLDM_FireBullets` with
  `BULLET_PLAYER_MP5` and `iTracerFreq = 1`.
- `cl_dll/ev_hldm.cpp`: both Glock fire events call `EV_HLDM_FireBullets`
  with `BULLET_PLAYER_9MM` and `iTracerFreq = 1`.
- `cl_dll/ev_hldm.cpp`: `EV_FireAP9` calls `EV_HLDM_FireBullets` with
  `iTracerFreq = 1` for both its multiplayer `BULLET_PLAYER_9MM` branch and
  its singleplayer `BULLET_PLAYER_MP5` branch.
- `cl_dll/ev_hldm.cpp`: Python, Taurus, and both sniper events use
  `iTracerFreq = 1`.
- `cl_dll/ev_hldm.cpp`: both shotgun events use `iTracerFreq = 1`, so every
  pellet gets a tracer.
- `cl_dll/ev_hldm.cpp`: chaingun uses `iTracerFreq = 2`, so about half of its
  per-event bullets get tracers.

The client-side event is what creates the local visual tracer. For the current
singleplayer-focused tracer tests, the server player `FireBulletsPlayer` path is
left alone.

## Tracer cadence

`EV_HLDM_CheckTracer` increments `g_tracerCount[idx - 1]` and creates a tracer
when:

```cpp
iTracerFreq != 0 && ((*tracerCount)++ % iTracerFreq) == 0
```

So `2` means every other bullet, starting with the first eligible shot for that
player counter. `0` disables tracers. `1` means every bullet, and also leaves the
normal impact decal/sound behavior enabled. Most enabled player weapons use `1`;
chaingun uses `2` to keep its tracer density lower.

## Start and end points

The event fire functions call `EV_GetGunPosition(args, vecSrc, origin)` before
`EV_HLDM_FireBullets`.

`EV_GetGunPosition` uses the event origin plus view height:

- local player: predicted local view height from `EV_LocalPlayerViewheight`
- remote/crouching player: `VEC_DUCK_VIEW` when `args->ducking == 1`
- otherwise: `DEFAULT_VIEWHEIGHT`

`EV_HLDM_FireBullets` traces from that eye/gun source to the impact endpoint.
When a tracer is due, `EV_HLDM_CheckTracer` now tries to use viewmodel
attachment 0 for local player tracers. If the attachment is not available yet or
is not plausibly near the gun source, it falls back to the old synthetic player
offset:

```cpp
vecTracerSrc = vecSrc + Vector(0, 0, -4) + right * 2 + forward * 16;
```

For non-player entities, the tracer starts directly at `vecSrc`.

## Manual viewmodel offsets

Local player attachment-origin tracers can be manually adjusted in
`cl_dll/ev_hldm.cpp`, in `g_TracerViewmodelOffsets`.

Each row is keyed by viewmodel path and applies an offset from attachment 0 in
local view axes:

```cpp
{ "models/v_9mmAR.mdl",      forward, right, up }, // MP5
{ "models/v_9mmhandgun.mdl", forward, right, up }, // Glock
{ "models/v_ap9.mdl",        forward, right, up }, // AP9
{ "models/v_357.mdl",        forward, right, up }, // Python
{ "models/v_taurus.mdl",     forward, right, up }, // Taurus
{ "models/v_shotgun.mdl",    forward, right, up }, // Shotgun
{ "models/v_hkg36.mdl",      forward, right, up }, // Sniper
{ "models/v_mosin.mdl",      forward, right, up }, // TFC Sniper
{ "models/v_tfac.mdl",       forward, right, up }, // Chaingun
```

Positive `forward` moves the tracer start farther down the barrel, positive
`right` moves it to the player's right, and positive `up` moves it upward.

## Adding tracers to another player weapon

1. In the matching client event function, pass the desired `iTracerFreq` to
   `EV_HLDM_FireBullets`.
2. Add a `g_TracerViewmodelOffsets` row for its viewmodel if it should use
   attachment-origin tracers.
3. Keep using the weapon's current `EV_GetGunPosition` source unless the weapon
   already has a deliberate muzzle offset.
4. If the weapon currently passes `0` for `tracerCount`, switch it to
   `&g_tracerCount[idx - 1]` before enabling a non-zero frequency.
5. Pick the bullet type deliberately. `EV_HLDM_CheckTracer` currently creates
   tracers for all bullet types via the `default` case, but MP5-specific impact
   handling suppresses decal/sound on tracer shots.

Weapons currently enabled this way: MP5, Glock, AP9, Python, Taurus, shotgun,
both snipers, and chaingun.
