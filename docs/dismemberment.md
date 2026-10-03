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

The feature stays experimental pending gameplay review. `lpzombie` remains
unconverted. Persistent parts retain the existing oldest-first 128-piece limit;
the corpse solver has a separate 64-corpse budget.
