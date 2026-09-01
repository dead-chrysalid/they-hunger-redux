# Bullet tracer notes

## Every shot traces

Hitscan tracers no longer have a cadence or per-player counter. Every call to
the client event `EV_HLDM_FireBullets` creates one tracer per round or shotgun
pellet through `EV_HLDM_CreateTracer`.

The monster/server `CBaseEntity::FireBullets` path likewise emits one
`TE_TRACER` for every traced round or pellet. Its old `iTracerFreq` argument was
removed, along with the equivalent unused argument in `FireBulletsPlayer`, so a
weapon cannot silently fall back to "every N shots" behavior.

With physical bullets enabled, the client hitscan effect deliberately yields to
the server-owned ballistic projectile. Each physical round or pellet is its own
visible projectile entity, avoiding a duplicate instant tracer and premature
impact effect.

With physical bullets disabled, the ray and tracer still happen in the firing
event. Damage, blood, hit feedback, material sound, decal, particles, and impact
flash use the stored trace after the configured `sv_hitscan_impact_delay_min` to
`sv_hitscan_impact_delay_max` travel time. No arrival-time retrace can redirect a
shot that was already logically resolved.

## Start and end points

The event fire functions call `EV_GetGunPosition(args, vecSrc, origin)` before
`EV_HLDM_FireBullets`.

`EV_GetGunPosition` uses the event origin plus view height:

- local player: predicted local view height from `EV_LocalPlayerViewheight`
- remote/crouching player: `VEC_DUCK_VIEW` when `args->ducking == 1`
- otherwise: `DEFAULT_VIEWHEIGHT`

`EV_HLDM_FireBullets` traces from that source to the impact endpoint.
`EV_HLDM_CreateTracer` tries viewmodel attachment 0 for local player tracers. If
the attachment is unavailable or implausibly far from the gun source, it falls
back to the synthetic player offset:

```cpp
vecTracerSrc = vecSrc + Vector(0, 0, -4) + right * 2 + forward * 16;
```

For non-player entities, the tracer starts directly at `vecSrc`.

## Impact flash configuration

The short point light attached to bullet impacts is configured in the F9 cvar
editor under **Bullet Impact Flash**:

- `r_bullet_impact_flash`: master enable
- `r_bullet_impact_flash_enemies`: also flash on enemy/model hits; disabled by
  default so the original behavior remains world-impact-only
- `r_bullet_impact_flash_red`, `r_bullet_impact_flash_green`, and
  `r_bullet_impact_flash_blue`: light color channels
- `r_bullet_impact_flash_radius`: starting light radius in world units
- `r_bullet_impact_flash_lifetime`: lifetime and derived fade time in seconds
- `r_bullet_impact_flash_intensity`: ray-traced light intensity multiplier;
  `1.0` preserves the original brightness

World and brush hits still use the shared engine impact effect, including its
spark particles. Enemy/model hits allocate only the configured point light, so
enabling them does not add wall-style sparks or decals to character models.

## Manual viewmodel offsets

Local player attachment-origin tracers can be adjusted in
`cl_dll/ev_hldm.cpp`, in `g_TracerViewmodelOffsets`.

Each row is keyed by viewmodel path and applies an offset from attachment 0 in
local view axes:

```cpp
{ "models/weapons/view/v_9mmar.mdl",      forward, right, up }, // MP5
{ "models/weapons/view/v_9mmhandgun.mdl", forward, right, up }, // Glock
{ "models/weapons/view/v_ap9.mdl",        forward, right, up }, // AP9
{ "models/weapons/view/v_357.mdl",        forward, right, up }, // Python
{ "models/weapons/view/v_taurus.mdl",     forward, right, up }, // Taurus
{ "models/weapons/view/v_shotgun.mdl",    forward, right, up }, // Shotgun
{ "models/weapons/view/v_hkg36.mdl",      forward, right, up }, // Sniper
{ "models/weapons/view/v_mosin.mdl",      forward, right, up }, // TFC Sniper
{ "models/weapons/view/v_tfac.mdl",       forward, right, up }, // Chaingun
```

Positive `forward` moves the tracer start farther down the barrel, positive
`right` moves it to the player's right, and positive `up` moves it upward.

## Adding another hitscan weapon

Call `EV_HLDM_FireBullets` once from the client event with its actual round or
pellet count. Add a `g_TracerViewmodelOffsets` row only if its attachment-origin
tracer needs a model-specific correction. The shared event and server paths
handle one trail per shot automatically.
