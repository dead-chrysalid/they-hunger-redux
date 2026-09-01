# Physical bullets

Player firearms and NPC/turret guns share a server-authoritative ballistic bullet entity. Each round starts at the firing origin (with the established first-person muzzle offset for the player), advances through swept traces, accumulates gravity drop, and applies the original bullet damage and impact effects only when it arrives.

The client weapon event keeps muzzle flash, recoil, sound, and brass ejection, but skips its old immediate impact trace while physical bullets are enabled.

## Archived cvars

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `sv_physical_bullets` | `0` | Enables the experimental physical-bullet path. Stored-trace hitscan is the default. |
| `sv_bullet_speed` | `6000` | Initial travel speed in world units per second. |
| `sv_bullet_gravity` | `0.5` | Gravity multiplier relative to `sv_gravity`. |
| `sv_bullet_size` | `4` | Projectile-model cross-section and swept collision diameter in world units. |
| `sv_bullet_aim_mode` | `1` | Player aiming mode: `0` keeps the legacy parallel muzzle path; `1` converges the muzzle toward the camera trace. NPC aiming is unchanged. |
| `sv_bullet_zero_distance` | `1024` | Fallback convergence distance when the camera trace does not hit anything. Clamped to `64` and the weapon's range. |

Travel speed, player aim mode, fallback zero distance, and projectile size are sampled when a round is spawned. Gravity and swept collision size are refreshed during flight. Weapon-defined range still limits total travel distance.

In convergence mode, spread first selects a ray through the camera. If that ray hits something, the player bullet leaves the visible muzzle aimed geometrically toward the hit point. If it misses, the bullet aims toward the configured zero point on the camera ray. Gravity is deliberately not compensated, so the crosshair remains a line-of-sight reference and long-range drop stays part of the ballistic behavior. The actual swept projectile remains authoritative and can hit nearby cover between the muzzle and the camera-selected point.

Visuals use Half-Life MMOD's exact type-specific physical projectile models (`bullet`, `bullet_small`, and `bullet_buckshot`). Their studio textures retain MMOD's `STUDIO_NF_ADDITIVE` flag. The matching xash-rt renderer translates only additive studio textures from RGB intensity to smooth straight alpha at load time, then submits only those meshes to RayTracedGL1 as translucent and emissive; ordinary studio-model textures are unaffected. Projectile models render without sprite or beam tails.

Collision uses a centre trace plus four radius-offset traces for each flight segment. This keeps hitgroups precise for direct hits while making a visibly overlapping bullet count as a hit instead of behaving like an infinitely thin ray.

## Resource use

Each airborne round uses one server edict. The server edict budget is raised from the inherited GoldSrc value of 900 to 2048. Xash3D allocates the edict array from this setting and supports 13-bit entity indices (8192 total), so 2048 remains within the engine protocol and the per-frame visible-entity ceiling.

The highest raw entity count in the shipped maps is 818, and many of those map entities are removed after spawning. At the default 6000-unit bullet speed, even the 30-round-per-second chaingun only keeps roughly 41 rounds airborne across the maximum 8192-unit weapon range. No normal active-bullet cap is needed. If unusual low-speed/high-fire-rate settings bring the total active entity count within 64 edicts of the configured limit, new volleys use the original hitscan path until space is available; this avoids Xash3D's hard allocation failure while preserving map-logic headroom.

Delayed server frames are divided into short ballistic substeps (up to 64 before a final catch-up trace), preserving swept collision and gravity curvature through ordinary hitches without allowing an unbounded recovery loop.

The system intentionally does not add multiplayer prediction, penetration, drag, or ricochet behavior.

## Default stored-trace hitscan

With physical bullets disabled, firearms still perform their authoritative ray trace at firing time. Muzzle flash and the complete bullet trail appear immediately, while the resulting damage and impact presentation are replayed from the stored target, hitgroup, point, plane, direction, attacker, and damage type after a short distance-scaled delay. The target is not retraced when the impact arrives.

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `sv_hitscan_impact_delay` | `1` | Enables delayed hitscan impacts. Set to `0` for the original fully immediate hitscan behavior. |
| `sv_hitscan_impact_delay_min` | `0.02` | Delay in seconds at the start of the weapon's trace. |
| `sv_hitscan_impact_delay_max` | `0.06` | Delay in seconds at the end of the weapon's trace. |

All three settings are exposed in the F9 cvar editor under **Gameplay / Deferred Hitscan**. The two delay controls use millisecond-resolution sliders from `0.000` to `0.250` seconds; the console remains available for values outside the editor's practical range.

The minimum and maximum may be entered in either order and are clamped to non-negative values. Server damage/blood/hit feedback and client material sound/decal/impact flash use the same trace-fraction interpolation. Pending impacts are short-lived, non-saveable entities; if the server is within 64 edicts of its configured limit, that hit resolves immediately instead of risking an allocation failure.
