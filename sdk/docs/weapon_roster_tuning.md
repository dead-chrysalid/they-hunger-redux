# Weapon roster tuning

This feature remains unreleased for further weapon iteration.

## Follow-up weapon polish (2026-09-03)

- Scout is a five-bolt semi-auto magazine weapon, with 10 bolts in its initial
  pickup. Shots 1–4 use shoot/ads_shoot; the fifth uses shoot_empty/ads_shoot_empty.
  Empty idle, draw, sprint and ADS states remain active until reloaded. Both
  reload sequences take 2.558 seconds. Their model events own reload audio.
- V toggles an RPG-style persistent server laser-spot entity. Its own think
  traces every 0.01 seconds, placing the dot one unit above the hit plane.
  The two laserdot material entries in rt/data/textures.json had forceIgnore
  enabled; both are now false. The previous custom client dot/message is removed.
  No-hit traces have no dot;
  holster, items, ADS, sprint and reload hide it without losing the toggle.
- AWP/G3SG1 target 25 FOV immediately when their 0.4-second ADS-in starts,
  easing zoom while the screen fades to black. At completion the mesh becomes invisible,
  and the original scope overlay/circular mask appears. Studio audio still runs
  while scoped. Release restores the mesh and plays ADS-out with smooth FOV
  recovery and no blackout. FOV eases in and out identically; the special snap
  to 25 is removed. Scope ADS-in/out sound events are suppressed.
  Scout uses its model sights at 25 FOV, without the sniper overlay.
  Scope mask and reticle share the same latched presentation state. Blackout
  covers an ADS-hold animation received before the FOV update; once active,
  stale predicted FOV cannot drop the overlay. Exit/reload/draw cancel the latch.
- Knife stealth uses stamina message mode 2, showing a yellow bar and STEALTH
  label with the existing smoothing, low-resource pulse and visibility behavior.
  Oxygen (mode 1) takes priority underwater. Ability changes force a HUD update.
- Quick-item use cancels ADS/stealth before saving its return pose, without a
  complete weapon holster/deploy. It cannot return to a hidden scope or an
  undraining stealth ability during the item animation.
- The oversized muzzle flash sprites were not scaled when their attachment
  positions moved closer to the eye. Geometry, attachments and first-person
  flash sprites now share `engine/common/viewmodel_scale.h`. Non-viewmodel
  flashes are unchanged.
- Viewmodel events use a per-animation frame cursor, preventing frame-zero
  muzzle flashes (and earlier sounds) from being emitted repeatedly while
  latched sequencetime equals animtime. Muzzle flash temp sprites are submitted
  once and expire before the next frame, avoiding a flash at the previous muzzle
  location on high-refresh displays.
- Draw animations accept actions after 0.15 seconds; otherwise their authored
  animation runs to completion. Reload state blocks sprint on both server and
  predicted movement via PM_PLAYER_WEAPON_RELOADING, including Mossberg's
  after_reload sequence. Sprint requests no longer replace the reload animation.
  Sprint-out is immediately interruptible by firing, ADS, reload or abilities;
  without input its authored animation still finishes normally.
- Tesla's six animated additive lightning meshes render as projected 3D
  non-world primitives, composited after the ray-traced first-person gun. The RT
  world raster pass ignores first-person visibility, so it cannot reliably draw
  these viewmodel cards. The temporary straight attachment beams are removed.
  TeslaShot carries the damaging hitscan endpoint; its local beam is attached to
  muzzle 1 instead of the player's eye, while world observers use the server
  shot origin. No duplicate tracer or second visual trace is used.
- Flashlight impulse 100 is handled before weapon/item animation and tank gates.
- M60 retains the 30% movement penalty but can sprint: input allows 227.85 u/s
  instead of capping at 147; sprint detection scales the configured threshold
  by the same encumbrance (200 becomes 140). MovementSpeedTests covers this.
- Right-click stabs use MDL sequence 4 on hit and 5 on miss; Valve Bat also uses
  its stab2/stab3 variants. Stabs have 1.5x damage. Umbrella and Valve Bat use
  twice their primary cooldown; Knife uses three times its primary cooldown.
  They cost 200 stamina for Umbrella, 300 for Valve Bat and 150 for Knife.
  Knife stabs cancel stealth and retain the backstab bonus. World impacts
  use vanilla texture material sounds; metal, vents, grates and metal breakables
  use weapons/valvebat/tomahawk_wall.wav at its original pitch. The legacy client
  texture-sound path is suppressed for melee so it cannot add a second clang.
  shared by the melees, without duplicating or moving the authored sound asset.
  Impact sound is resolved before damage destroys brush geometry. Metal
  breakables no longer layer their pitch-randomized damage clang over melee
  strikes; actual destruction sounds remain. MeleeImpactTests covers routing.
- Chainsaw is once again the original CChainsaw class, not the generic roster
  approximation: original startup/loop/end, four secondary slashes with their
  delayed second pass, fuel timing, directional box hit detection, blood/kill
  overlay and skill-based damage. Only FUEL ammo/HUD slot and quick-item cleanup
  adapt it to the new system. It retains its original draw/attack timings.

`RosterScopeTests` exercises the actual shared presentation function, including
partial entry, completion, exit, cancellation and invalid viewing contexts.
Model animation/event/attachment checks are offline; in-game visual checks are
left to the user. Test five Scout shots/reload, Five-seveN V on a nearby wall,
both scopes (including early release and Q), knife V, and Tesla while moving,
firing and switching items. This work is not a release.

## Controls and items

V (`+weaponability`, sharing the reserved `IN_ALT1` input bit) toggles knife sneak,
Beretta/M4A1 silencers, or the Fiveseven laser. Ability presses respect weapon
cooldowns, reloads, sprint transitions and item-use locks. Right mouse is ADS
for guns, stab for the three melee weapons, and secondary slash for chainsaw.
5 (`slot5`) cycles adrenaline, grenade and Evil Rat; Q (`lastinv`) uses the selection.
The item icon and count slide down and fade out while the new selection slides
in from above over 0.22 seconds. Server inventory messages reconcile the locally
predicted selection without restarting a matching transition.

## Cadence and damage

Firing may restart a fire sequence before its recovery animation finishes.
Idle waits for the full sequence; reload, ADS and sprint-in keep
their authored durations. Sprint-out is cancellable immediately; draw has a
0.15-second action lock. Semi-auto requires release between shots and accepts
a press during cooldown once that cooldown expires.

| Weapon | Minimum interval (seconds) |
| --- | ---: |
| Umbrella | 0.50 |
| Valve bat | 0.65 |
| Knife | 0.28 |
| Chainsaw | 0.10 |
| Beretta | 0.22 |
| Deagle | 0.42 |
| Uzi | 0.075 |
| Fiveseven | 0.24 |
| M4A1 | 0.10 |
| Mossberg | 0.82 |
| AWP | 1.55 |
| G3SG1 | 0.31 |
| Scout | 0.85 (five-bolt magazine) |
| Tesla | 0.56 |
| M60 | 0.09 |

`ROSTER_DAMAGE_SCALE` in `dlls/weapon_roster.cpp` applies one third of the original
roster damage to bullets, pellets, Scout bolts, melee (including breakable/zombie
overrides). The restored chainsaw uses its original skill damage, not this
multiplier. Floating-point bullet damage avoids rounding
small pellet damage down. Headshot, silencer and backstab multipliers still apply.
Quick-use items and enemy damage are separate from this weapon tuning.

Adrenaline healing and its blue flash are delayed until the `inject.wav` event
read from the live viewmodel (currently frame 23 at 25 FPS: 0.92 seconds). Its use
duration is read from the same sequence. The model plays the sound; no server
sound is layered on top. Pending healing is cancelled on death and reset on
spawn/save restore. Mossberg insert audio similarly comes only from the model's
frame-4 event at 43 FPS.

Grenades leave the player's hand at frame 40 of the 30 FPS throw sequence
(1.333 seconds after Q). Evil Rat uses frame 10 of the 30 FPS general throw
sequence (0.333 seconds). The inventory count is reserved immediately, while
projectile creation is cancelled if the player dies before that frame.

## Viewmodel size investigation (2026-09-03)

Offline frame-zero skinning of the actual MDLs, including their first animation
blend and attachments, gives these forward extents in model space:

| Model | Forward extent | At engine scale (0.025 metres/unit) |
| --- | ---: | ---: |
| Umbrella visible mesh | 14.00 units | 0.35 m |
| Mossberg muzzle attachment | 67.91 units | 1.70 m |
| AWP muzzle attachment | 121.64 units | 3.04 m |

The unmirrored input and current mirrored AWP/Mossberg have matching skinned
geometry spans and forward attachment distances; their lateral signs reverse as
expected. The raw sequence bounds differ after recompilation, so those bounds
alone are not a reliable measurement of visible reach. The oversized forward
extent is in the supplied models, rather than a scale added by the SDK.

`engine/ref/gl/gl_studio.c:R_DrawViewModel` requests a compressed depth range,
but the RT `pglDepthRange` implementation updates raster viewport depth only.
Studio meshes are uploaded with `RG_MESH_PRIMITIVE_FIRST_PERSON`; the ray-tracing
instance still has an identity transform. The meshes therefore intersect actual
world geometry at their authored size.

The RT studio submission now normalizes all 15 roster weapons (including the
glass knife) and three item viewmodels around the camera. Archived cvar
`rt_viewmodel_reach` defaults to `0.5` metres. `0` disables normalization; positive
values are clamped to 0.05–2 metres, and never enlarge an asset. The knife already
fits the target. World/pickup models, melee range and damage are unchanged.

Each model uses a fixed denominator measured by skinning every integer frame of
every sequence, then rounding maximum forward mesh/muzzle reach up to a whole
unit. This is an approximate animated reach target, not a wall collision clamp;
procedural sway, rotation and fractional-frame interpolation may exceed it a
little. Scout's deliberately off-screen `tag_bullet` vertices are excluded from
the size measurement, not from rendering. Remeasure the table in
`engine/common/viewmodel_scale.h` when authoring new model animations or proportions.

`P' = eye + scale * (P - eye)` preserves perspective framing and ADS alignment.
One scale across all poses avoids animation-dependent size changes. Vertices and
attachments use the same correction, so attachment-based flash lights, sprites,
casings and tracer starts follow the new muzzle. Bone rotations/normals remain
unscaled. Mossberg uses 20/73 scale (~27%), AWP 20/126 (~16%); both now reach about
half a metre rather than metres into the world. The MDL assets remain unchanged.

The RT camera near distance also changes from 4 units (10 cm) to 0.1 units
(2.5 mm). `cameraNear` becomes the primary ray minimum distance in RayTracedGL1;
leaving it at 4 would discard close ADS surfaces after scaling. This cutoff
applies to the scene, not only the weapon. Geometry crossing the eye or other
parts of the weapon still requires an animation/pose correction.

Verification is offline plus a complete feature build; no game was launched.
Manual checks: Mossberg ADS firing in open space and next to a wall; AWP scope
alignment; muzzle flashes/tracers; knife sneak; item-use animation. Compare
`rt_viewmodel_reach 0.5` with `0` (authored scale) or `0.35` (shorter reach).

## ADS procedural motion

Archived console controls apply to the combined walking and turning motion,
after smoothing, without changing authored animation or weapon recoil:

| Cvar | Default | Meaning |
| --- | ---: | --- |
| `cl_viewmodel_sway_ads` | 0.35 | ADS motion multiplier, 0 disables procedural sway |
| `cl_viewmodel_sway_ads_limit` | 0.35 | Maximum combined positional offset in game units |
| `cl_viewmodel_sway_ads_angle_limit` | 0.5 | Maximum combined angular offset in degrees |

## Tracers

Roster hitscan bullets send `RosterTrail` (shooter byte and six coordinate values)
for each authoritative pellet endpoint. The client uses the existing tracer
renderer and attachment 0 of each new firearm, with the established fallback for
unavailable attachments. This does not repeat damage or trace impacts client-side.
Physical bullets retain their projectile models; Tesla keeps lightning and Scout
keeps its bolt. Existing tracer colour, width, alpha and speed controls still apply.
