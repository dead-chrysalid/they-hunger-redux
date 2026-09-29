# Campaign balance review — polish proposal

The 35 CFG changes were approved and applied in `polish` on 2026-09-26. The map and weapon suggestions remain unimplemented. The approved snapshot is [`skill.balance-proposal.cfg`](skill.balance-proposal.cfg). It copies all 144 current enemy settings, marks 35 changes with `APPROVED: previous ...`, and leaves the rest unchanged. The per-map counts are in [`campaign-balance-map-audit.csv`](campaign-balance-map-audit.csv).

## Method and limits

I read the entity lumps in 58 campaign BSPs (`thintro`, `they1`–`they56`, including `they30a`) from the `polish` runtime. Episode entry maps are `thintro`, `they16`, and `they30`. I counted direct pickups, breakable contents, placed hostiles, finite maker budgets, and unlimited makers separately. A maker budget is a maximum if its triggers fire, not a mandatory fight count. Breakable loot can be missed, drops require kills, scripted entities may be inaccessible, and maps can be revisited. I excluded allies, decorative `monster_generic`, and cockroaches from placed hostiles. A Barney counts as a zombie cop only with spawnflag 64.

Some BSP entities override skill health. These include 16 placed zombies, one fresh zombie, several zombie cops, and two Apache. Three `they43` zombies deliberately have 5 HP; two late Apache have 50 and 40 HP. The CFG will not change those authored values. Preserve cinematic exceptions unless playtesting suggests otherwise.

Supply values from the SDK: adrenaline restores 30 HP; 9mm pickups give 12, 24, or 30 rounds; shotgun ammo gives 6 shells; rifle ammo gives 15 or 20 rounds; .308 gives 3; fuel gives 20; and 5.7mm gives 15. Zombie cops can drop a Beretta with 4 rounds. Soldiers can drop a Mossberg with 4 shells or M4A1 with 12 rounds. These are possible supplies, not guaranteed collections.
The CSV includes per-map loose ammo units by type and possible rounds from placed zombie-cop and soldier drops. It also shows potential drops from finite makers separately. Drop columns are upper bounds because enemies may not spawn, carry a droppable gun, die where the player can reach them, or be killed at all.

| Episode | Maps | Placed hostiles | Finite maker budget | Unlimited hostile makers | Adrenaline direct + breakable | Ammo direct + breakable | Weapons direct + breakable |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 (`they1`–`they15`) | 15 | 275 | 169 | 0 | 23 + 14 | 17 + 19 | 23 + 5 |
| 2 (`they16`–`they29`) | 14 | 179 | 113 | 1 | 27 + 24 | 15 + 27 | 32 + 9 |
| 3 (`they30`–`they56`, including `they30a`) | 28 | 281 | 178 | 6 | 41 + 31 | 28 + 10 | 36 + 9 |

These are map entity counts, not an ammo-to-kill ratio. Unlimited makers and backtracking rule out a reliable campaign-wide ratio.

## CFG proposal

**Regular enemy HP (now active).** Easy changes are small or absent: the basic zombie goes 57 to 60 HP. Normal raises common enemies enough to resist a few more body hits: zombie 72 to 90, fresh zombie 85 to 115, zombie cop 45 to 60, hound 28 to 42, soldier 65 to 95, Kelly 45 to 70, and bullsquid 70 to 100. Hard raises body-shot cost further: zombie 90 to 135, fresh zombie 105 to 170, soldier 81 to 145, Kelly 56 to 110, and bullsquid 88 to 150. The file also proposes proportional increases for head crabs, zombie chickens, barnacles, the Hand, and zombie bulls. Zork, Mega Squid, Cyber Franklin, Chester Rockwood, and Apache already have large health pools or authored encounter rules, so their values stay put. Enemy damage and heal amounts stay unchanged for this first pass.

**Aim on Hard (now active).** `sk_th_hitgroup_head3` changed from 3 to 4. The Beretta deals 7 base damage. Against an ordinary zombie, the old Normal was roughly 11 body or 4 head hits; the new Normal (90 HP) is 13 body or 5 head hits. The new Hard (135 HP) is 20 body or 5 head hits. These are simple unarmored calculations; suppressors, spread, and model hitboxes alter real outcomes. Hard therefore rewards reliable head hits while making careless body fire costly. This multiplier can also affect bosses when their hitgroups permit it.

**Shared attacks.** Chicken bite uses head-crab damage; The Hand uses twice that value. Zombie bull and Mega Squid use bullsquid bite damage; zombie bull also uses bullsquid whip damage. Cyber Franklin uses Zork punch damage. Their health is independently tunable, but these attack values are shared in code. The proposal leaves attack damage unchanged.

## Supply suggestions — not applied

Each numbered item is an optional map edit to consider after testing the health proposal.

- **MAP-01, `they5` (high):** 61 placed or finite-maker hostile opportunities, 3 potential adrenaline pickups, one 30-round 9mm box, four breakable 12-round clips, and one breakable 6-shell box. Add one `ammo_12ga` (6 shells) on the main route and one `item_adrenaline` (30 HP) after the densest wave if the Normal HP increase strains the early kit. Beretta and Mossberg already appear, so no new gun is needed.
- **MAP-02, `they7` (medium):** 20 hostile opportunities, no heal and no loose ammo. The placed Mossberg brings some ammo. Add one `item_adrenaline` near the exit; add one 6-shell box only if reserves from `they5` and `they6` commonly run out.
- **MAP-03, Episode 2 chainsaw fuel (high):** The chainsaw appears in `they16`, but Episodes 1 and 2 have **no** `ammo_fuel` pickup. The next fuel is at `they35`. Add one 20-fuel pickup in `they17` and another in `they24`, preferably off the shortest route. This supports ordinary chainsaw use without making Massacre's 10-fuel kill reward trivial.
- **MAP-04, Episode 3 Five-Seven (high):** Five Five-Sevens exist, three in `they31`, but the campaign has **no** `ammo_57x28mm` pickup. Add one 15-round pickup in `they31` and another around `they35` or `they37`. Duplicate pistols provide some ammo but are an awkward sole source.
- **MAP-05, Episode 3 rifle (medium):** The M4A1 appears in `they32` and M60 in `they40`, but all three loose Episode 3 `ammo_556x45mm` pickups are in `they53`. Soldier drops appear earlier but depend on combat and occur mainly later. Add one 20-round pickup at `they32` and another at `they48`. `they48` has 53 hostile opportunities, a 50-round M60, no loose ammo, and three heals only inside breakables; consider one direct 30-HP adrenaline there.
- **MAP-06, final encounters (test first):** `they53` already offers M60, AWP, Mossberg, Deagle, a breakable Uzi, eight loose ammo pickups, and six potential adrenaline pickups. `they54`–`they56` have no placed ammo or heals while boss entities continue across those maps. Test a clean Episode 3 run entering `they54` with ordinary reserves. If it runs dry, add one 20-round rifle box and one 30-HP adrenaline at the `they54`/`they55` handoff; add another fallback near `they56` only if necessary. Repeated boss entities across transitions may represent one continuing encounter.

## Weapon placement

The broad progression is in place. Episode 1 offers Beretta, Mossberg, Deagle, Scout and M4A1. Episode 2 adds chainsaw (`they16`), Uzi (`they19`), G3SG1 (`they20`), AWP (`they23`), and Tesla (`they24`). Episode 3 adds Five-Seven (`they31`), knife (`they32`), and M60 (`they40`), and repeats heavy weapons. `they53` offers a generous final loadout. Static entity presence does not establish whether a pickup is reachable.

- **WEAPON-01, optional stricter Episode 1 roster:** Scout and Deagle appear together in `they6`; M4A1 first appears in `they9`, with further Episode 1 placements in `they10`, `they11`, and a breakable in `they13`. That is five firearm types by mid Episode 1. If “limited roster” means Beretta/Mossberg/rare Deagle, move the Scout to an Episode 2 cache and defer those M4A1 placements. If the current variety feels right, keep them: Episode 2 still introduces five weapon types. This is a design choice rather than a missing placement.
- **WEAPON-02, Episode 3 opening:** `they30` has no weapon pickup. `they30a` supplies a Mossberg; `they31` adds melee choices and three Five-Sevens. The `they30` monsters look scene-controlled, but test a fresh Episode 3 start to ensure the player reaches `they30a` without needing an unprovided weapon. These maps have no `game_player_equip` inventory.

The approved skill values and the umbrella/valvebat damage increase are active in `polish`; BSPs remain unchanged. The MAP and WEAPON identifiers can be reviewed separately.
