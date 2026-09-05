# Campaign combat-economy audit

Generated from the entity lumps of the shipped campaign BSPs before the balance implementation. Counts are static design exposure, not a claim that every optional enemy or pickup is encountered. `Ammo` is shown as `type×packs/rounds` using the pre-balance pack sizes, so the table remains a record of the placement audit rather than a live inventory projection. Finite monster-maker output is included in `Enemies`; infinite makers are listed separately and excluded from totals. `Drops` are deterministic loot from hostile soldiers/zombie cops if killed. Normal Barney drops are tracked separately because killing or losing allies is not assumed.

## Per-map inventory

| Map | Enemies | Mix | Infinite makers | Ammo | Weapons | Items | Hostile drops | Ally drop exposure |
|---|---:|---|---|---|---|---|---|---|
| they1 | 1 | Headcrab×1 | — | — | — | — | — | — |
| they2 | 0 | — | — | — | — | — | — | — |
| they3 | 31 | Zombie×25, Headcrab×4, Leech×2 | — | — | — | Adrenaline×1 | — | — |
| they4 | 31 | Zombie×28, Headcrab×2, Snark×1 | — | — | Beretta×2, Umbrella×1 | Adrenaline×2, Grenade×1 | — | — |
| they5 | 60 | Zombie×41, Headcrab×12, Snark×6, Leech×1 | — | 5.56mm×1/20 | G3SG1×1, Mossberg×1 | Adrenaline×1 | — | — |
| they6 | 22 | Zombie×18, Headcrab×3, ZombieCop×1 | — | 9mm×1/20, 5.56mm×1/20, 12ga×1/12 | Mossberg×1, G3SG1×1, Deagle×1 | Adrenaline×2 | Beretta×1 | — |
| they7 | 19 | Zombie×7, Headcrab×6, Barnacle×4, Leech×2 | — | — | Mossberg×1 | — | — | Beretta×1 |
| they8 | 24 | Zombie×11, Leech×6, Headcrab×5, Barnacle×2 | — | 9mm×1/20 | — | Adrenaline×1 | — | Beretta×1 |
| they9 | 27 | Zombie×22, ZombieCop×3, Headcrab×2 | — | 5.56mm×2/60 | Beretta×2, M4A1×1, Mossberg×1 | Adrenaline×4 | Beretta×3 | — |
| they10 | 36 | Zombie×22, Headcrab×5, ZombieCop×4, Leech×3, Ichthy×2 | — | 9mm×1/20, 5.56mm×1/20 | Beretta×2, Mossberg×1, M4A1×1 | Adrenaline×3, Grenade×1 | Beretta×4 | — |
| they11 | 41 | Zombie×24, ZombieCop×12, Snark×3, Leech×2 | — | 5.56mm×1/20, 12ga×1/12 | G3SG1×1 | Adrenaline×1 | Beretta×12 | Beretta×1 |
| they12 | 38 | Zombie×20, ZombieCop×10, Headcrab×6, Ichthy×2 | — | 12ga×1/12 | G3SG1×1 | Adrenaline×2 | Beretta×10 | — |
| they13 | 39 | Zombie×15, Headcrab×14, ZombieCop×8, Snark×2 | — | 5.56mm×1/30 | Mossberg×1 | Adrenaline×3 | Beretta×8 | — |
| they14 | 68 | Zombie×38, ZombieCop×14, Headcrab×12, Snark×3, Barnacle×1 | — | 9mm×1/20, 5.56mm×2/50, 12ga×1/12 | Deagle×2, Mossberg×1 | Adrenaline×3, Grenade×1 | Beretta×14 | — |
| they15 | 7 | Zombie×4, ZombieCop×3 | — | — | — | — | Beretta×3 | — |
| they16 | 48 | Zombie×26, Headcrab×13, ZombieCop×8, Snark×1 | — | — | Beretta×2, G3SG1×1, Chainsaw×1, Umbrella×1 | Adrenaline×3 | Beretta×8 | Beretta×1 |
| they17 | 19 | Zombie×9, ZombieCop×3, Headcrab×3, Bullsquid×2, Snark×2 | — | — | Mossberg×2 | — | Beretta×3 | — |
| they18 | 26 | Zombie×8, Bullsquid×5, Headcrab×5, Houndeye×4, ZombieCop×3, +1 types | — | — | M4A1×1, Valve bat×1 | Adrenaline×1 | Beretta×3, Mossberg×1 | — |
| they19 | 35 | Zombie×15, Headcrab×9, Houndeye×6, Soldier×4, Ichthy×1 | — | 9mm×1/20 | Beretta×2, Uzi×1 | — | M4A1×3, Mossberg×1 | Beretta×2 |
| they20 | 16 | Zombie×6, Leech×3, Houndeye×3, ZombieCop×1, Soldier×1, +2 types | — | — | G3SG1×1, Mossberg×1, Uzi×1, Valve bat×1 | Adrenaline×1 | Beretta×1, Mossberg×1 | Beretta×2 |
| they21 | 11 | Houndeye×9, A.Grunt×2 | — | 5.56mm×1/30 | G3SG1×1, M4A1×1 | Adrenaline×1 | — | Beretta×4 |
| they22 | 8 | A.Grunt×4, Snark×2, Zombie×2 | — | — | — | Adrenaline×3 | — | — |
| they23 | 21 | A.Grunt×11, ZombieCop×6, Hand×4 | — | 12ga×2/24 | — | Adrenaline×2 | Beretta×6 | — |
| they24 | 23 | Vort×10, Zombie×4, A.Grunt×3, Houndeye×3, Headcrab×2, +1 types | — | 5.56mm×1/20 | Valve bat×1, Beretta×1 | Adrenaline×3 | — | Beretta×1 |
| they25 | 19 | Vort×9, Headcrab×6, Zombie×3, A.Grunt×1 | — | 9mm×1/20, 5.56mm×1/20, 12ga×1/12 | Mossberg×1, G3SG1×1, Deagle×1 | Adrenaline×2 | — | Beretta×1 |
| they26 | 4 | Snark×2, Vort×2 | — | 12ga×1/12 | Beretta×2 | Adrenaline×2 | — | — |
| they27 | 26 | ZombieCop×9, Houndeye×8, Headcrab×3, Vort×3, A.Grunt×2, +1 types | — | 9mm×1/20, 5.56mm×2/50 | M4A1×1, Deagle×1, Mossberg×1 | Adrenaline×4, Grenade×1 | Beretta×9, M4A1×1 | — |
| they28 | 13 | Zombie×5, ZombieCop×2, Vort×2, Headcrab×2, Hand×1, +1 types | — | — | Valve bat×1, Deagle×1 | Adrenaline×1 | Beretta×2 | — |
| they29 | 21 | Zombie×7, ZombieCop×6, Vort×4, Houndeye×3, A.Grunt×1 | Vort×1 | — | M4A1×1 | Adrenaline×3 | Beretta×6 | — |
| they30 | 4 | Zombie×2, Vort×1, Headcrab×1 | — | — | — | — | — | — |
| they30a | 14 | Zombie×9, Vort×3, ZombieCop×1, Hand×1 | — | — | Mossberg×1 | Adrenaline×3 | Beretta×1 | — |
| they31 | 14 | Zombie×6, Vort×2, Hand×2, A.Grunt×2, Headcrab×2 | — | — | Fiveseven×3, Valve bat×1, Umbrella×1, Beretta×1 | Adrenaline×5 | — | — |
| they32 | 29 | Vort×10, Houndeye×7, Leech×3, Zombie×3, A.Grunt×2, +3 types | — | 5.56mm×1/30, .308×1/5 | AWP×1, Mossberg×1, M4A1×1 | Adrenaline×4, Grenade×1 | M4A1×1 | — |
| they33 | 13 | Zombie×6, Headcrab×3, Ichthy×2, ZombieCop×1, Vort×1 | — | 9mm×1/20, .308×1/5, fuel×1/20 | AWP×1, Valve bat×1 | Adrenaline×1 | Beretta×1 | — |
| they34 | 16 | Zombie×10, Houndeye×4, A.Grunt×1, Headcrab×1 | — | — | — | — | — | — |
| they35 | 30 | Zombie×14, Chicken×6, Houndeye×5, Hand×2, ZombieCop×1, +2 types | — | .308×1/5, fuel×4/80 | Fiveseven×2, Chainsaw×2, Mossberg×1 | Adrenaline×3 | Beretta×1 | — |
| they36 | 18 | Zombie×5, ZombieCop×5, Vort×3, ZombieBull×2, Leech×2, +1 types | — | fuel×1/20 | Mossberg×1 | Adrenaline×1 | Beretta×5 | — |
| they37 | 21 | Vort×11, Chicken×9, ZombieCop×1 | — | — | Fiveseven×1, Mossberg×1 | — | Beretta×1 | — |
| they38 | 13 | Vort×10, ZombieBull×2, ZombieCop×1 | — | — | Mossberg×1 | Adrenaline×2 | Beretta×1 | — |
| they39 | 6 | BabyKelly×3, Vort×2, MegaSquid×1 | — | 9mm×2/60 | — | Adrenaline×2, Grenade×1 | — | — |
| they40 | 22 | Vort×14, Zombie×4, ZombieCop×3, Hand×1 | — | — | — | Adrenaline×2 | Beretta×3 | — |
| they41 | 1 | Headcrab×1 | — | — | Chainsaw×1 | — | — | — |
| they42 | 1 | ZombieBull×1 | — | — | — | — | — | — |
| they43 | 15 | Zombie×8, Soldier×5, ZombieCop×1, ZombieBull×1 | Zombie×2 | 9mm×1/20 | Valve bat×1 | Adrenaline×3 | M4A1×5, Beretta×1 | — |
| they44 | 42 | Zombie×20, Vort×11, Soldier×10, ZombieBull×1 | — | .308×2/10 | Valve bat×1, AWP×1, Mossberg×1 | Adrenaline×2 | M4A1×9, Mossberg×1 | — |
| they45 | 15 | Zombie×4, Soldier×4, Vort×3, Leech×2, Apache×1, +1 types | Zombie×1 | fuel×1/20 | Mossberg×1, AWP×1 | Adrenaline×3 | M4A1×2, Mossberg×2 | — |
| they46 | 16 | Houndeye×5, Chicken×4, Zombie×3, Soldier×3, ZombieBull×1 | — | fuel×1/20 | Umbrella×1 | — | M4A1×2, Mossberg×1 | — |
| they47 | 20 | Soldier×9, Zombie×7, ZombieBull×3, Chicken×1 | Zombie×2 | fuel×1/20 | — | Adrenaline×1 | M4A1×8, Mossberg×1 | — |
| they48 | 13 | Soldier×5, Houndeye×3, Zombie×2, ZombieCop×2, Headcrab×1 | — | — | M60×1 | — | M4A1×5, Beretta×2 | Beretta×2 |
| they49 | 23 | Soldier×10, Houndeye×8, Vort×3, A.Grunt×1, Hand×1 | — | fuel×1/20 | AWP×1 | Adrenaline×3 | M4A1×7, Mossberg×3 | — |
| they50 | 10 | Soldier×6, Zombie×3, Headcrab×1 | — | — | Uzi×1 | Adrenaline×4 | Mossberg×4, M4A1×2 | — |
| they51 | 7 | Soldier×4, A.Grunt×1, Houndeye×1, Vort×1 | — | — | — | — | M4A1×2, Mossberg×2 | — |
| they52 | 9 | Vort×6, Soldier×2, Houndeye×1 | — | — | — | — | M4A1×1, Mossberg×1 | — |
| they53 | 15 | Houndeye×8, ZombieCop×5, Zombie×1, Franklin×1 | — | 9mm×3/150, .50AE×1/7, .308×1/5 | AWP×2, M60×1 | Adrenaline×2 | Beretta×5 | Beretta×8 |
| they54 | 4 | Franklin×1, Zombie×1, Apache×1, Boss×1 | — | — | — | — | — | — |
| they55 | 4 | Soldier×3, Boss×1 | — | — | — | — | M4A1×3 | — |
| they56 | 1 | Apache×1 | — | — | — | — | — | — |

## Episode totals

### Episode 1

- Maps: they1–they15; 444 finite hostile encounters plus 0 infinite hostile maker sources.
- Enemy mix: Zombie×275, Headcrab×72, ZombieCop×55, Leech×16, Snark×15, Barnacle×7, Ichthy×4.
- Fixed loose ammo: 5.56mm×9, 12ga×4, 9mm×4; rounds: 5.56mm×220, 9mm×80, 12ga×48.
- Weapon pickups: Mossberg×7, Beretta×6, G3SG1×4, Deagle×3, M4A1×2, Umbrella×1; their starting ammo: 5.56mm×280, 9mm×180, 12ga×112, .50AE×42.
- Deterministic hostile-drop ammo exposure: 9mm×1650.
- Quick items: Adrenaline×23, Grenade×3.

### Episode 2

- Maps: they16–they29; 290 finite hostile encounters plus 1 infinite hostile maker sources.
- Enemy mix: Zombie×85, Headcrab×44, ZombieCop×38, Houndeye×37, Vort×30, A.Grunt×24, Snark×7, Bullsquid×7, Soldier×7, Hand×6, Leech×3, Ichthy×2.
- Fixed loose ammo: 5.56mm×5, 12ga×4, 9mm×3; rounds: 5.56mm×120, 9mm×60, 12ga×48.
- Weapon pickups: Beretta×7, Mossberg×5, G3SG1×4, M4A1×4, Valve bat×4, Deagle×3, Uzi×2, Chainsaw×1, Umbrella×1; their starting ammo: 5.56mm×400, 9mm×330, 12ga×80, .50AE×42, fuel×25.
- Deterministic hostile-drop ammo exposure: 9mm×1140, 5.56mm×240, 12ga×48.
- Quick items: Adrenaline×26, Grenade×1.

### Episode 3

- Maps: they30–they56; 396 finite hostile encounters plus 5 infinite hostile maker sources.
- Enemy mix: Zombie×108, Vort×81, Soldier×62, Houndeye×42, ZombieCop×21, Chicken×20, Headcrab×13, ZombieBull×12, A.Grunt×8, Hand×7, Leech×7, Apache×4, BabyKelly×3, Ichthy×2, Franklin×2, Boss×2, Snark×1, MegaSquid×1.
- Fixed loose ammo: fuel×10, 9mm×7, .308×6, 5.56mm×1, .50AE×1; rounds: 9mm×250, fuel×200, .308×30, 5.56mm×30, .50AE×7.
- Weapon pickups: Mossberg×8, AWP×7, Fiveseven×6, Valve bat×4, Chainsaw×3, Umbrella×2, M60×2, Beretta×1, M4A1×1, Uzi×1; their starting ammo: 5.56mm×260, 5.7mm×240, 12ga×128, 9mm×90, fuel×75, .308×35.
- Deterministic hostile-drop ammo exposure: 5.56mm×2820, 9mm×630, 12ga×240.
- Quick items: Adrenaline×41, Grenade×2.

## What the numbers say

- The campaign exposes 1,130 finite hostile encounters. Six infinite hostile makers sit on top of that; 41 additional infinite makers produce allies or ambient creatures. Infinite makers must stay outside any “ammo per enemy” calculation.
- Episode 1 contains 444 finite hostiles, 62% of them zombies. Its apparent scarcity is defeated by 55 hostile zombie cops: their current full Beretta drops expose 1,650 rounds of 9mm. Fixed 9mm contributes only another 260 rounds.
- Episode 2 has 290 finite hostiles and already exposes 1,530 rounds of 9mm plus 760 rounds of 5.56mm when weapon pickups and hostile drops are included. This is enough to erase the intended handgun-to-rifle transition.
- Episode 3 before the army (`they30`–`they42`) currently exposes 240 rounds of 5.7mm and 195 fuel, which supports the desired Fiveseven/chainsaw identity. However, it also places the AWP, Mossberg, and M4A1 as early as `they32`. The army/late phase (`they43`–`they56`) exposes 2,960 rounds of 5.56mm, almost entirely from soldiers dropping weapons with 60 rounds each.
- There are 89 adrenaline pickups, but only two campaign grenades in episode 3 and no Evil Rat pickups. Scout/Tesla progression is not connected at all: the maps contain no Scout or Tesla weapon pickup and no bolt or battery pack. Pack-size tuning cannot fix a zero-placement ammo economy.
- Thirty map entities carry explicit health overrides, including late zombies at 80–160 HP and scripted Apaches at 40–50 HP. Preserve these on the first pass; changing the global skill values will not affect them.

## Implemented baseline

Treat medium difficulty as the authored baseline. Use 0.8× HP on easy and 1.25× on hard after rounding to useful breakpoints. Keep the 3× monster head multiplier. Most importantly, remove the hidden `ROSTER_DAMAGE_SCALE` division and store actual gameplay damage in the roster; the current raw values being three times their delivered damage makes balancing unnecessarily error-prone.

### Enemy HP (medium)

| Enemy | Current | Proposed | Intent |
|---|---:|---:|---|
| Headcrab / Chicken | 10 | 12 | One umbrella hit; two weak pistol body hits. |
| Leech / Snark | 2 | 2 | Utility nuisance, not an ammo tax. |
| Houndeye | 20 | 28 | Melee-friendly but no longer incidental splash fodder. |
| Barnacle | 25 | 30 | Cheap to shoot, still worth avoiding. |
| Vortigaunt / Baby Kelly | 30 | 45 | Three to five mid-tier body hits, two good headshots. |
| Zombie cop / Barney | 35 | 45 | Makes the hostile cop sturdier without inflating its loot value. |
| Zombie | 50 | 72 | Raised 30% from the initial baseline; fresh zombies retain their separate durability premium. |
| Human soldier | 50 | 65 | One AWP body shot; two M4 headshots plus a graze. |
| Bullsquid | 40 | 70 | A durable mid-tier threat instead of a pistol-speed kill. |
| Zork (alien grunt classname) | 450 effective | 1,760 | Phase-driven target. At the 90% threshold, roughly 176 body damage exposes the heart; heart hits retain the 10× multiplier. |
| Ichthyosaur | 150 | 180 | Keeps underwater encounters threatening. |
| Apache (default) | 250 | 300 | Small increase; retain the 40/50 HP scripted overrides initially. |
| Hand | 20 (derived) | 24 explicit | Decouple from headcrab tuning. |
| Zombie bull | 200 (derived) | 240 explicit | Decouple from bullsquid tuning. |
| Mega Squid | 400 (derived) | 650 explicit | Boss-class reserve target. |
| Cyber Franklin | 540 (derived) | 600 explicit | Late-game sustained-damage target. |
| TH boss | 500 (derived) | 700 explicit | Supports late Tesla/M60 expenditure. |

The custom enemies should receive their own skill cvars rather than multiplying common-enemy HP. Otherwise a small bullsquid or alien-grunt adjustment causes a disproportionate boss swing.

### Weapon damage actually delivered

`Head` assumes the standard 3× multiplier. Values are per projectile/pellet; the Mossberg total assumes all eight pellets connect. Umbrella and knife deliberately have no headshot.

| Weapon | Current body / head | Proposed body / head | Notes |
|---|---:|---:|---|
| Umbrella | 9.3 / — | 10 / — | Heavy: 15 body. |
| Valve bat | 12.7 / 38 | 14 / 42 | Heavy: 21 / 63; preserve breakable bonus. |
| Knife | 8 / —; zombie 21.3 | 8 / —; zombie 24 | Heavy 12, zombie heavy 36; stealth back hit remains 2×. |
| Chainsaw | 8 per 0.1s tick / — | 8 per 0.1s tick / — | Keep 80 DPS AoE; fuel availability is its real limiter. |
| Beretta | 6.3 / 19 | 7 / 21 | Silenced: 4.9 body / 31.5 head. |
| Deagle | 16 / 48 | 20 / 60 | High certainty per rare round. |
| Uzi | 5.3 / 16 | 5 / 15 | Efficiency below Beretta; burst DPS is the reward. |
| Fiveseven | 8.3 / 25 | 9 / 27 | Episode 3 opening workhorse. |
| M4A1 | 9 / 27 | 10 / 30 | Silenced: 7 body / 45 head. |
| Mossberg | 3.7 / 11 per pellet (29.3 / 88 total) | 5 / 15 per pellet (40 / 120 total) | Strong close-range economy, poor partial-hit economy. |
| AWP | 38.3 / 115 | 60 / 180 | One body shot for standard soldiers; ammunition stays very rare. |
| G3SG1 | 14 / 42 | 16 / 48 | Clearly above M4A1, below AWP efficiency. |
| Scout | 24 / 72 | 28 / 84 | Recover placement before evaluating this number. |
| Tesla | 19.3 / 58 | 24 / 72 | Late special weapon; recover placement and battery economy first. |
| M60 | 11.3 / 34 | 12 / 36 | Modest per-shot lead over M4A1; belt and fire rate provide power. |

### Healing, packs, starts, and drops

- Adrenaline: reduce 35 HP to **30 HP**. With 89 fixed pickups this leaves recovery generous enough for action-heavy play, while a single item no longer erases most of a bad exchange.
- Map weapon starting ammo: Beretta 15, Deagle 7, Uzi 30, Fiveseven 20, M4A1 30, Mossberg 8, AWP 5, G3SG1 10, Scout 5, Tesla 4, M60 50, Chainsaw 25 fuel.
- Enemy weapon drops use a separate ammo payload from map pickups: zombie-cop Beretta **4×9mm**, rifle soldier **12×5.56mm**, shotgun soldier **4 shells**. This reduces episode 1 cop-drop exposure from 1,650 to 220 rounds and episode 3 soldier-drop exposure from 3,060 to roughly 700 rounds without removing the satisfaction of looting enemies.

| Existing map entity | New ammo | Current | Proposed |
|---|---|---:|---:|
| `ammo_9mmclip`, `ammo_glockclip` | 9mm | 20 | 12 |
| `ammo_9mmbox` | 9mm | 50 | 30 |
| `ammo_th_ap9` | 9mm | 30 | 24 |
| `ammo_357` | .50 AE | 7 | 4 |
| `ammo_th_taurus`, `ammo_nails` | 5.7×28mm | 20 | 15 |
| `ammo_9mmAR`, `ammo_mp5clip` | 5.56×45mm | 30 | 20 |
| `ammo_einar1` | 5.56×45mm | 20 | 15 |
| `ammo_buckshot`, `ammo_shells` | 12ga | 12 | 6 |
| `ammo_th_sniper` | .308 Winchester | 5 | 3 |
| `ammo_crossbow` | Bolt | 5 | 5 |
| `ammo_gaussclip` | Battery | 6 | 4 |
| `ammo_chainsawfuel` | Fuel | 20 | 20 |

## Placement corrections required before tuning by feel

- Episode 1 should not hand out G3SG1s at `they5`, `they6`, `they11`, and `they12` if it is meant to remain a premium rifle. Rebind those old `weapon_einar1` placements to a lower-tier weapon or reserve only one for a set-piece reward.
- Episode 2 resets successfully, but `they16` immediately supplies G3SG1 and chainsaw. Keep the chainsaw only if this episode is intentionally teaching it; otherwise move its first acquisition later and let Beretta/Uzi carry the opening.
- Episode 3's intended arc is clearest if `they31` keeps the Fiveseven, `they35` introduces the chainsaw, and the `they32` AWP/M4A1/Mossberg placements are delayed or rebound. Army drops from `they43` can then introduce the M4A1 naturally.
- Add the first Tesla plus a small battery supply in the late army phase, around `they49`–`they51`; add the first M60 no earlier than its existing `they48` placement. The Scout likewise needs one deliberate acquisition and bolt packs before its balance can be judged.
- Grenades and Evil Rats need placement work independently of ammo tuning: episode 3 currently has only two grenades and no Rat pickups.

This is now the coded baseline, not a final difficulty claim. The next useful pass is for you to play one opening, one midgame, and one late-army checkpoint from each episode before adjusting further.

