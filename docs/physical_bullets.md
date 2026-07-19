# Physical bullets

Player firearms and NPC/turret guns share a server-authoritative ballistic bullet entity. Each round starts at the firing origin (with the established first-person muzzle offset for the player), advances through swept traces, accumulates gravity drop, and applies the original bullet damage and impact effects only when it arrives.

The client weapon event keeps muzzle flash, recoil, sound, and brass ejection, but skips its old immediate impact trace while physical bullets are enabled.

## Archived cvars

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `sv_physical_bullets` | `1` | Enables physical bullets. Set to `0` for the original hitscan path. |
| `sv_bullet_speed` | `6000` | Initial travel speed in world units per second. |
| `sv_bullet_gravity` | `0.5` | Gravity multiplier relative to `sv_gravity`. |
| `sv_bullet_size` | `4` | Yellow point diameter, swept collision diameter, and trail width in world units. |
| `sv_bullet_trail_length` | `96` | Maximum yellow trail length in world units. Set to `0` to hide trails. |

Travel speed and point size are sampled when a round is spawned. Gravity and swept collision size are refreshed during flight; the local single-player client reads trail length and width directly from the same archived cvars. Weapon-defined range still limits total travel distance.

Collision uses a centre trace plus four radius-offset traces for each flight segment. This keeps hitgroups precise for direct hits while making a visibly overlapping bullet count as a hit instead of behaving like an infinitely thin ray.

## Resource use

Each airborne round uses one server edict. Its exact-length trail is rebuilt as a short-lived client beam each frame, so it does not consume another server edict; client beam capacity is raised to 512 in the source-controlled `gameinfo.txt`. The bullet model and angles identify and orient the trail through fields already carried by the stock entity delta, without custom per-bullet network metadata. The server edict budget is raised from the inherited GoldSrc value of 900 to 2048. Xash3D allocates the edict array from this setting and supports 13-bit entity indices (8192 total), so 2048 remains within the engine protocol and the per-frame visible-entity ceiling.

The highest raw entity count in the shipped maps is 818, and many of those map entities are removed after spawning. At the default 6000-unit bullet speed, even the 30-round-per-second chaingun only keeps roughly 41 rounds airborne across the maximum 8192-unit weapon range. No normal active-bullet cap is needed. If unusual low-speed/high-fire-rate settings bring the total active entity count within 64 edicts of the configured limit, new volleys use the original hitscan path until space is available; this avoids Xash3D's hard allocation failure while preserving map-logic headroom.

Delayed server frames are divided into short ballistic substeps (up to 64 before a final catch-up trace), preserving swept collision and gravity curvature through ordinary hitches without allowing an unbounded recovery loop.

The system intentionally does not add multiplayer prediction, penetration, drag, or ricochet behavior.
