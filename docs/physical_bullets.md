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

Travel speed and size are sampled when a round is spawned. Gravity and trail length are read during flight, though bullets normally live for only a fraction of a second. Weapon-defined range still limits total travel distance.

The system intentionally does not add multiplayer prediction, penetration, drag, or ricochet behavior.
