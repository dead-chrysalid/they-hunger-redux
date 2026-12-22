# Experimental dismemberment feature

Converted actors use an appearance group followed by five attached/wounded
groups. Barney retains his gun/hand group; nurse retains her needle group.
Lethal anatomical hits and subsequent corpse damage detach a rigid prop,
remove that ragdoll collider group and start paired blood fountains.

Manual targets require single-player cheats and clear floor in front of the
player. Targets have 20 health. Test lethal hits and cuts on intact dead bodies.

| Command | Appearance range |
| --- | --- |
| `dismemberment_zombie` | 0–10; 1 and 3 begin headless |
| `dismemberment_fresh` | 0–10; 1 begins headless |
| `dismemberment_zombiecop` | Skin 1, 2 or 4 |
| `dismemberment_zombie2` | 0–5 |
| `dismemberment_zombie3` | 0–4 |
| `dismemberment_nurse` | 0–1 |
| `dismemberment_nursezombie` | 0–1 |
| `dismemberment_skeleton` | 0 |

Mod Settings includes **Enemy Ragdolls** (server and client together) and
**Dismemberment** (`sv_dismemberment`, default on). Cuts require Valvebat,
Knife, Chainsaw, Deagle, Shotgun, AWP, Scout or M60. Physical bullets and delayed
hitscan retain the firing weapon, including when the player switches before
impact. Chainsaw kills detach at least three available parts, including the
struck part when applicable. Other zombie damage preserves the body.

Dismemberment also requires both `sv_ragdolls` and `cl_ragdolls`, including
when changed from the console. Enabling dismemberment in the menu enables
ragdolls; disabling ragdolls disables dismemberment. Existing physical corpses
and detached parts preserve their current poses when physics is disabled.
Stump pulses use the same textured blood spray/drop sprites as heavy bullet
hits, with five diminishing bursts over roughly three seconds.

Physics retains 120 Hz contacts and boot sweeps. Crowds use 48 solver iterations
above 96 active bodies and 32 above 240; smaller scenes retain 80. Entity lookup
uses an index, and bodygroup removal is only checked when selectors change.
Settled corpses retain their pose and a single compound hit collider. Tests
cover overlapping piles, freeze/wake, disabling physics and floor contacts.

Aim at a detached part within 128 units and press interact to pick it up;
press interact again to drop, or primary fire to throw. The weapon is hidden
and cannot fire while carrying. A collision-aware velocity controller holds
the part's physical center 64 units in front of the rendered camera, following
each rendered frame rather than trailing server updates. Death, disabling physics or loss of
holder updates releases it. Carried parts are protected from oldest-first
eviction. Parts remain outside the interaction candidate/outline system.
Pickup samples a small area around the aim ray, with walls blocking every
sample. Carry commands account for the network's 1/1000-second token precision
and use the client's actual physics token after validation.
Hold right mouse and drag to rotate the item while the camera stays still.
Carry input uses an explicit reliable `BodyCarry` message, independent of
weapon prediction (`cl_lw`); resets, deleted held entities and release clear it.
Throwing blocks the weapon until primary fire is released, on both server and
client prediction. A thrown item can deal 10 club damage once to a living enemy
within its first two seconds of flight; drops and friendly hits deal no damage.
The short-lived hit tracker samples the actual physics pose and sweeps against
server enemy hulls, with walls blocking the sweep. Repeat throws replace the
previous tracker, so a single throw cannot score duplicate hits.

Dead headcrabs, chickens, crawling hands and mosquitoes, skeleton pieces including the remaining skeleton torso, and
zombie torsos with all five anatomical parts removed are also eligible. Alive
monsters and partially dismembered zombie corpses are excluded. Carrying a
multi-body corpse preserves its relative collider poses and joint connections.
Living monsters contribute their current server collision bounds as kinematic
physics hulls. Detached parts and carried/thrown corpse objects contact and
rebound against these hulls before a killing blow. Moving actors wake resting
parts they overlap; dead/hidden/out-of-snapshot actors retire their hulls.
Ordinary corpse piles retain their existing collision policy, and player
movement continues to ignore the client-owned remains.

Each flesh cut plays one of six supplied flesh sounds at the detached piece.
Skeleton breakup plays none of these sounds.
The copies used in-game have 5.5-fold input gain with a soft peak limiter
(3.5–4.4 times the original RMS level), full playback volume and reduced
distance attenuation. Desktop originals remain unchanged. The reproducible
authoring script is in the content worktree's `.workspace/audio` directory.

Skeletons use `islave.mdl` and one `islave_parts.mdl` bank. With dismemberment
enabled, every death detaches the head, both arms and both legs without blood.
The remaining torso retains its ragdoll. Skeleton breakup applies to any cause
of death. Normal nurse skirt panels formerly bound to thighs now follow the
pelvis to prevent stretching when ragdoll legs separate. Friendly nurse model
overrides also support lethal and corpse cuts.

The flashlight remains at 100, including restored saves. The omitted
`elev1_trim` texture reference in `they30a` is restored from its original WAD;
27 BSP faces match the affected scene primitive. Scene geometry is unchanged.

The four new families add 75 closed parts in four shared banks. Zombie2 head
accessories follow the head; zombie3 tools follow the right arm. Granny's dress
stays on the torso and her exposed legs are cut below it. Nurse hair follows
the head and the left-hand needle disappears with the left arm. Scientist
overrides using the converted nurse retain complete appearances and alter only
the needle group during healing animation events. Bip02 nurse bone names are
resolved by their anatomical suffix when positioning props and blood.

Fresh hand audit checks every original hand face and wrist binding across 31
animation poses. The source hand weights remain: moving only palm interiors to
the unused hand pivots stretched the wrist in legacy animations. Specific
remaining visual hand issues need an appearance and pose from manual review.

The feature stays experimental pending review of these latest changes. The
user accepted zombie2, zombie3 and nurses, except the normal nurse skirt issue.
`lpzombie` remains
unconverted. Persistent parts retain the existing oldest-first 128-piece limit;
the corpse solver has a separate 64-corpse budget.

## Modern models

A `.glb` describes its own parts, so it needs no code. Its `gore` settings name
the model with the loose pieces and, for each part, the bodygroup (attached,
stump), hitgroup, first joint, stump joint, and the cut's point and normal. The
pieces model has the same bodygroups in the same order, each empty or with the
piece. `SkelWithParts` in `dlls/zombie.cpp` finds them.
