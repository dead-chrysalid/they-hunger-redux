# Physical bullets

Player firearms and NPC/turret guns share a server-authoritative ballistic bullet entity. Each round starts at the firing origin (with the established first-person muzzle offset for the player), advances through swept traces, accumulates gravity drop, and applies the original bullet damage and impact effects only when it arrives.

The client weapon event keeps muzzle flash, recoil, sound, and brass ejection, but skips its old immediate impact trace while physical bullets are enabled.

## Archived cvars

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `sv_physical_bullets` | `1` | Enables physical bullets. Set to `0` for the original hitscan path. |
| `sv_bullet_speed` | `6000` | Initial travel speed in world units per second. |
| `sv_bullet_gravity` | `0.5` | Gravity multiplier relative to `sv_gravity`. |
| `sv_bullet_size` | `4` | Projectile-model cross-section and swept collision diameter in world units. |
| `sv_bullet_trail_length` | `96` | Maximum yellow trail length in world units. Set to `0` to hide trails. |
| `cl_bullet_trail_width` | `1.25` | Client tracer width in world units. |
| `cl_bullet_trail_alpha` | `0.5` | Client tracer opacity/brightness from `0` to `1`. |

Travel speed and projectile size are sampled when a round is spawned. Gravity and swept collision size are refreshed during flight; the local single-player client reads trail length directly from the server cvar and owns the archived width/alpha controls. Weapon-defined range still limits total travel distance.

Visuals use Half-Life MMOD's type-specific physical projectile models (`bullet`, `bullet_small`, and `bullet_buckshot`) together with its dedicated `bullet_tracer` artwork. The models retain MMOD's geometry and embedded textures, but their additive texture backgrounds are converted to fullbright alpha-tested cutouts because xash-rt does not reproduce classic studio-model additive blending. The tracer sprite is stored as GoldSrc `SPR_INDEXALPHA`: the original MMOD grayscale streak supplies per-pixel opacity while the client beam supplies its yellow color. These conversions preserve the MMOD profiles without allowing their black texture backgrounds to become visible geometry in xash-rt. The client derives the tracer direction from successive rendered/network positions rather than entity angles, so the streak follows gravity and shots fired above or below the horizon. The observed distance also limits a newly spawned trail so it grows from the muzzle instead of extending behind it immediately.

Collision uses a centre trace plus four radius-offset traces for each flight segment. This keeps hitgroups precise for direct hits while making a visibly overlapping bullet count as a hit instead of behaving like an infinitely thin ray.

## Resource use

Each airborne round uses one server edict. Its exact-length trail is rebuilt as a short-lived client beam each frame, so it does not consume another server edict; client beam capacity is raised to 512 in the source-controlled `gameinfo.txt`. The three bullet model indices identify ballistic entities through fields already carried by the stock entity delta, without custom per-bullet network metadata. All projectile models and the tracer texture are precached during world setup, before the client requests their indices. The server edict budget is raised from the inherited GoldSrc value of 900 to 2048. Xash3D allocates the edict array from this setting and supports 13-bit entity indices (8192 total), so 2048 remains within the engine protocol and the per-frame visible-entity ceiling.

The highest raw entity count in the shipped maps is 818, and many of those map entities are removed after spawning. At the default 6000-unit bullet speed, even the 30-round-per-second chaingun only keeps roughly 41 rounds airborne across the maximum 8192-unit weapon range. No normal active-bullet cap is needed. If unusual low-speed/high-fire-rate settings bring the total active entity count within 64 edicts of the configured limit, new volleys use the original hitscan path until space is available; this avoids Xash3D's hard allocation failure while preserving map-logic headroom.

Delayed server frames are divided into short ballistic substeps (up to 64 before a final catch-up trace), preserving swept collision and gravity curvature through ordinary hitches without allowing an unbounded recovery loop.

The system intentionally does not add multiplayer prediction, penetration, drag, or ricochet behavior.
