# Fatty, executioner, dog and mosquito

Four enemies on modern skeletal models (`dlls/th_enemies.cpp`). No map uses
them yet; summon them with the commands below, or place the class in a map.

| Class | Behaviour |
| --- | --- |
| `monster_th_fatty` | Only walks, slowly. Swings either fist, or slams with both. Charges when he cannot land a hit |
| `monster_th_executioner` | Runs at moderate speed. Wide sweep, backswing and overhead chop. Drops his axe when killed |
| `monster_th_dog` | Fast, pants as it runs. Bites and claws up close, leaps from 120 to 380 units away |
| `monster_th_mosquito` | Flies around the player and spits blood |

All of them flinch while they keep moving, stagger after a lot of damage in a
short time, and turn toward a shooter they cannot see.

## Debug commands

Single player with `sv_cheats 1`:

| Command | Effect |
| --- | --- |
| `mob_spawn <name> [count] [passive]` | `fatty`, `executioner`, `dog`, `mosquito`, or any `monster_...` or `einar_...` class, where you look. Up to 16; `passive` ones do not attack |
| `mob_anim <sequence>`, `mob_anim off` | Loops one sequence on the mob you look at. An unknown name lists them all |
| `mob_layer <sequence>` | Plays a sequence over what it is doing |
| `mob_provoke` | The mob you look at uses its special attack at the next chance: fatty's charge, the dog's leap, the executioner's chop |
| `mob_kill [parts]` | Kills all mobs. Parts: `head left_arm right_arm left_leg right_leg`, or `all` |
| `mob_info` | Prints health, sequence, schedule and position to the server log |
| `mob_remove` | Removes all mobs |

`notarget` and `god` are useful with these.

## Balance

`skill.cfg` has `sk_th_fatty_*`, `sk_th_executioner_*`, `sk_th_dog_*` and
`sk_th_mosquito_*`, each with a value for the three difficulties. A new setting
also needs an entry in the table in `dlls/game.cpp`, or it reads as zero.

## The fatty's charge

He loses patience after 5 to 8 seconds of seeing his enemy without landing a
hit. A hit resets that to 6 to 10 seconds, a charge to 8 to 13.

He charges at an enemy 130 to 700 units away on about the same level, with
nothing in between. He screams and keeps turning toward the enemy for 1.5
seconds, then runs straight on without steering, 200 units past where the enemy
stood. He does not stagger while he runs. What ends the run:

| Met | Result |
| --- | --- |
| The player or another enemy of his | Thrown away, `sk_th_fatty_dmg_charge` damage; he skids to a halt |
| Wall | Crashes into it and reels for 3 seconds |
| Crate, planks, glass | Breaks, and he runs on |
| Ledge, friend, end of the distance | Skids to a halt |

## Gore

All four use wounds, dismemberment and ragdolls. A fatty or executioner cannot
be sawn in half: `AllowsExecution()` returns `FALSE`, so the chainsaw's
execution attack skips them. Its normal cutting attack still hurts them.

Severed limbs are not saved, like those of other enemies.

A dead mosquito can be picked up and thrown; see `dismemberment.md`.

## The executioner's axe

The axe he drops is the great cleaver, `weapon_pyramidaxe`. While it tumbles
it is a physics prop; `dropped_axe` moves the hidden weapon along with it. Once
it rests, or after 2.5 seconds, the prop is removed and the weapon appears in
the same pose, ready to be picked up. With ragdolls off, or after loading a
save made while it was tumbling, it lies flat on the floor instead.

## Animation events

| Event | Meaning |
| --- | --- |
| 1, 2 | Hit |
| 3 | Swing sound |
| 4 | Heavy hit, or the dog's jump |
| 5, 6 | Voice, body hits the ground |
| 7 | The dog's breath, once per running stride |
| 8 | The fatty's scream before a charge |
| 2010, 2011, 2012 | Footstep: fatty, executioner, dog |

The models are built by `tools/mobs` in the orchestration repository. The
format is described in the engine's `Documentation/skeletal-animation.md`.
