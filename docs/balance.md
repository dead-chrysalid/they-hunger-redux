# Balance: survival-horror pass (December 2026)

Resident Evil-style balance for the current arsenal. Tough enemies, body shots are
fine, ammo and medkits are the economy.

Where things live:

| what | where |
|---|---|
| damage, enemy health, pickup and medkit amounts per difficulty | `repos/content/HungerRedux/skill.cfg` |
| clip sizes, rounds in a found gun, ammo per pickup (Normal), axe damage | SDK `dlls/weapon_arsenal.cpp` |
| item placement per map | `repos/content/HungerRedux/pickups/<map>.txt`, generated |
| placement plan (weapon progression, economy constants) | `tools/balance/gen_pickups.py` |
| per-map budget table | `docs/balance-pickups.md` (`--report`) |
| layout loader, `pickups_report`, `pickups_autoreport` | SDK `dlls/pickup_layout.cpp` |

Regenerate after editing the plan:

```powershell
python tools\balance\gen_pickups.py --report docs\balance-pickups.md
```

## Difficulties

The menu offers **Easy** (skill 1) and **Normal** (skill 2). Skill 3 (old saves,
console) plays as Normal.

- Normal: zombie 100 HP, scarce ammo (about 45% of the enemies' total health
  per map), one medkit per ~1500 enemy HP.
- Easy: enemies about 70% health and weaker hits, every pickup and found gun
  carries 1.5x rounds, easy-only extra pickups on spare spots.
- A medkit heals 75 on both difficulties (Normal was 45 before the first playtest).

## Weapons (Normal and Easy alike)

| weapon | damage | clip | role |
|---|---|---|---|
| Umbrella | 8 (x1.2 light, x2.1 heavy) | - | auxiliary, the RE knife |
| Fire axe | 30-54 sweep, 50-90 chop (charge) | - | strong melee, found mid-arc |
| Great cleaver | 90-180 sweep, 150-300 chop | - | secret weapon (a crate in they46) |
| Colt 1902 | 12 | 10 | first pistol |
| Luger | 16 | 12 | pistol upgrade |
| Winchester | 8 x 10 | 7 | shotgun |
| Tommy gun | 11 | 50 | SMG |
| K43 | 70 | 10 | rifle: one head shot kills a zombie |
| Webley | 75 | 6 | magnum |
| TNT | 500, r 250 | - | crowd / Zork answer |

Hitgroups (bullets only): head x1.5 (Easy x1.6), arms and legs x0.85. Melee never
gets the head bonus. A Normal zombie takes 9 Colt body shots or 6 head shots.

## Enemies (Normal)

- Zombie 100, fresh zombie 120, zombie cop 90 (drops 5 loose 9mm, never the pistol),
  zombie soldier 130.
- Zombie dog 110: bites for 20, runs 1.3x, every dog in a pack attacks, a hit
  no longer sends it running. Deadlier than a zombie.
- Zork 500: its heart shows at half health and takes x3 damage there. A bonus,
  not a requirement; Zork-pack maps get an extra medkit and the ammo budget
  counts the Zorks' health.

## Progression

Each weapon strip (they16, they30, they42) restarts the arc:

1. They Hunger 1: umbrella + Colt (they4), Winchester (they6), Tommy (they9),
   Luger (they10), Webley (they12).
2. They Hunger 2: umbrella + Colt cache (they16), Winchester (they17), Tommy and
   fire axe (they18), Luger (they19), K43 (they20), Webley before the Zork pack (they23).
3. They Hunger 3: Colt + umbrella (they30a), fire axe + Winchester (they31),
   Tommy + Luger (they32), K43 (they33), chainsaw (they35), Webley (they36).
4. After the capture: umbrella + Luger (they43), fire axe + Winchester (they44),
   K43 (they45), great cleaver (they46, crate), Tommy (they47), Webley (they49).

## How placement works

The BSPs still contain the old rosters. When `pickups/<map>.txt` exists, a fresh
load of the map drops every weapon/ammo/medkit/explosive pickup from the BSP and
spawns the file's entries; crates drop what the file lists (or nothing). Saves
and returns to visited maps keep their own state. Spots are the mapper's: old
pickups, crates, and corpses as extra loot spots. Pickups that trigger map
scripts (`target=`) keep their trigger, and ammo/medkit pickups now fire it.

Check a layout in game (cheats on): `pickups_report` lists every pickup and flags
`SOLID` (inside geometry) or `AIR` (not resting). `pickups_autoreport <seconds>`
reports after each map load and runs the alias `sweep_next`, for sweeps over all maps.
