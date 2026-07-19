# Physical bullets

Player firearms and NPC/turret guns share a server-authoritative ballistic bullet entity. Each round starts at the firing origin (with the established first-person muzzle offset for the player), advances through swept traces, accumulates gravity drop, and applies the original bullet damage and impact effects only when it arrives.

The client weapon event keeps muzzle flash, recoil, sound, and brass ejection, but skips its old immediate impact trace while physical bullets are enabled.

## Archived cvars

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `sv_physical_bullets` | `1` | Enables physical bullets. Set to `0` for the original hitscan path. |
| `sv_bullet_speed` | `6000` | Initial travel speed in world units per second. |
| `sv_bullet_gravity` | `0.5` | Gravity multiplier relative to `sv_gravity`. |
| `sv_bullet_size` | `4` | Yellow point size and trail width in world units. |
| `sv_bullet_trail_length` | `96` | Maximum yellow trail length in world units. Set to `0` to hide trails. |

Travel speed and point size are sampled when a round is spawned. Gravity, trail length, and trail width are refreshed during flight. Weapon-defined range still limits total travel distance.

## Resource use

Each airborne round uses one server edict. Its exact-length trail is rebuilt as a short-lived client beam each frame, so it does not consume another server edict; client beam capacity is raised to 512 in the source-controlled `gameinfo.txt`. The server edict budget is raised from the inherited GoldSrc value of 900 to 2048. Xash3D allocates the edict array from this setting and supports 13-bit entity indices (8192 total), so 2048 remains within the engine protocol and the per-frame visible-entity ceiling.

The highest raw entity count in the shipped maps is 818, and many of those map entities are removed after spawning. At the default 6000-unit bullet speed, even the 30-round-per-second chaingun only keeps roughly 41 rounds airborne across the maximum 8192-unit weapon range. Moving trails to the client therefore gives ample headroom without an artificial active-bullet cap or a hitscan fallback under load.

Delayed server frames are divided into short ballistic substeps (up to 64 before a final catch-up trace), preserving swept collision and gravity curvature through ordinary hitches without allowing an unbounded recovery loop.

The system intentionally does not add multiplayer prediction, penetration, drag, or ricochet behavior.
