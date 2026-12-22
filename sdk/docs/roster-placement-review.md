# Polish roster and placement audit

## Pickup floor clearance

All 252 directly placed weapon, ammo, and item entities were raised by 8 units
across 47 maps. Weapons begin with a point-sized falling hull and ammo/items use
gravity or floor-drop logic, so origins placed exactly on a BSP plane can start
inside collision and fall through. The offset gives them clearance while keeping
their original XY positions, angles, flags, targets, and natural settling behavior.

The migration is recorded in `map-pickup-height-migration.json`. Its tool is
idempotent and rejects unexpected classname or origin drift. Every non-entity BSP
lump was preserved byte-for-byte during rewriting. Crate drops are unaffected
because they spawn after the crate breaks rather than at map initialization.

All 59 BSPs audited; 213 legacy placements canonicalized in 45 maps. No exact duplicate pickups or healing pairs within 48 units were found. Apart from the documented 8-unit pickup lift, quantities, flags, targets, and all other entity properties match the baseline; every non-entity lump was verified unchanged during rewriting.

Removed 18 obsolete implementation files excluded from the current CMake build; retained compatibility aliases and numeric weapon IDs. Consolidated 16 ammo aliases onto 12 definitions, corrected .308 to ammo_rifle.mdl, removed the unreachable generic chainsaw definition and redundant precaches. NPC drops and numbered breakable loot slots now produce canonical entities.

## Brief balance assessment

- Direct hostile placements: 667; finite hostile maker budget: 410; unlimited hostile makers: 7. Another 20 grunt rappel controllers can introduce soldiers. These are potential encounters, not guaranteed kills; triggers, routes and respawns matter.
- Healing: 91 direct adrenaline pickups plus 71 breakable drops. Canonicalization does not justify deleting separated supplies. Healing availability should be checked against carried-item limits during play.
- Knife has no direct placement or breakable drop. Five-seveN appears at they31 but has no dedicated 5.7 ammo placement/drop; repeated weapon pickups supply it. Deagle has only one loose ammo box and one breakable ammo box, making repeat weapon pickups important.
- Scout appears at they6; G3SG1 at they20, AWP at they23, Tesla at they24 and M60 at they40. Early Scout availability is a substantial progression choice; its bolt supplies are scarce. Map numbering is only an approximate progression order.
- they14 has 55 direct hostiles plus 13 finite spawned hostiles; they5 has 26 + 33; they16 has 33 + 15. Prioritize these encounter-heavy maps for supply/playthrough review. Unlimited hostile spawns occur in they29, they43, they45, they47 and they54.
- Grenades: 6 direct plus 16 breakable pickups; Evil Rat: only 1 direct and no breakable drops. Item variety is heavily weighted toward adrenaline. No balance quantities or combat tuning were changed.

## Roster supply counts

| Pickup | Direct | Breakable | First direct map |
|---|---:|---:|---|
| ammo_12ga | 8 | 18 | they6 |
| ammo_308win | 8 | 10 | they23 |
| ammo_50ae | 1 | 1 | they53 |
| ammo_556x45mm | 11 | 2 | they9 |
| ammo_556x45mm_marksman | 7 | 0 | they6 |
| ammo_9mm | 8 | 14 | they8 |
| ammo_9mm_box | 1 | 0 | they5 |
| ammo_9mm_uzi | 2 | 6 | they39 |
| ammo_battery | 2 | 0 | they24 |
| ammo_bolt | 2 | 2 | they6 |
| ammo_fuel | 9 | 0 | they35 |
| item_adrenaline | 91 | 71 | they3 |
| item_evilrat | 1 | 0 | they4 |
| item_grenade | 6 | 16 | they4 |
| item_suit | 3 | 0 | they2 |
| weapon_awp | 8 | 0 | they23 |
| weapon_beretta | 13 | 8 | they4 |
| weapon_chainsaw | 4 | 0 | they16 |
| weapon_deagle | 8 | 5 | they6 |
| weapon_fiveseven | 5 | 0 | they31 |
| weapon_g3sg1 | 2 | 2 | they20 |
| weapon_m4a1 | 9 | 1 | they9 |
| weapon_m60 | 3 | 0 | they40 |
| weapon_mossberg | 20 | 5 | they5 |
| weapon_scout | 2 | 0 | they6 |
| weapon_tesla | 2 | 0 | they24 |
| weapon_umbrella | 4 | 0 | they4 |
| weapon_uzi | 3 | 4 | they19 |
| weapon_valvebat | 9 | 0 | they5 |
| weapon_knife | 0 | 0 | none |
| ammo_57x28mm | 0 | 0 | none |

## Per-map placement counts

Hostiles include zombie-cop Barney flag 64; exclude friendly NPCs, corpses, decorative monsters and ambient animals. Finite and unlimited makers are separated. The invalid spawnobject="walky_tlit" on they51 was normalized to 0 (no drop), preserving its previous runtime behavior. NPC weapon drops, carried supplies, difficulty, scripted activation, route order and damage/health budgets are not modeled. Raw class counts and all maker types are in map-roster-audit.json.

| Map | Direct hostiles | Finite hostile budget | Unlimited hostile makers | Weapons | Ammo | Quick items | Breakable loot |
|---|---:|---:|---:|---:|---:|---:|---:|
| menu | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| thintro | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| they1 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| they2 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| they3 | 4 | 25 | 0 | 0 | 0 | 1 | 8 |
| they4 | 5 | 26 | 0 | 3 | 0 | 4 | 1 |
| they5 | 26 | 33 | 0 | 2 | 1 | 1 | 8 |
| they6 | 14 | 8 | 0 | 3 | 3 | 2 | 0 |
| they7 | 9 | 8 | 0 | 1 | 0 | 0 | 0 |
| they8 | 11 | 7 | 0 | 0 | 1 | 1 | 0 |
| they9 | 20 | 7 | 0 | 4 | 2 | 4 | 1 |
| they10 | 23 | 10 | 0 | 4 | 2 | 4 | 2 |
| they11 | 29 | 10 | 0 | 1 | 2 | 1 | 2 |
| they12 | 28 | 10 | 0 | 1 | 1 | 2 | 8 |
| they13 | 27 | 12 | 0 | 1 | 1 | 3 | 6 |
| they14 | 55 | 13 | 0 | 3 | 4 | 4 | 8 |
| they15 | 7 | 0 | 0 | 0 | 0 | 0 | 0 |
| they16 | 33 | 15 | 0 | 5 | 1 | 3 | 7 |
| they17 | 15 | 4 | 0 | 2 | 0 | 0 | 7 |
| they18 | 22 | 4 | 0 | 2 | 0 | 1 | 9 |
| they19 | 20 | 17 | 0 | 3 | 1 | 0 | 8 |
| they20 | 7 | 7 | 0 | 4 | 0 | 1 | 5 |
| they21 | 0 | 14 | 0 | 2 | 1 | 1 | 0 |
| they22 | 0 | 8 | 0 | 0 | 0 | 3 | 4 |
| they23 | 16 | 5 | 0 | 1 | 1 | 3 | 7 |
| they24 | 11 | 13 | 0 | 3 | 2 | 3 | 3 |
| they25 | 11 | 8 | 0 | 2 | 3 | 2 | 1 |
| they26 | 0 | 4 | 0 | 2 | 1 | 2 | 1 |
| they27 | 18 | 8 | 0 | 3 | 3 | 5 | 5 |
| they28 | 11 | 2 | 0 | 2 | 0 | 1 | 3 |
| they29 | 17 | 4 | 1 | 1 | 0 | 3 | 6 |
| they30 | 3 | 1 | 0 | 0 | 0 | 0 | 0 |
| they30a | 10 | 4 | 0 | 2 | 1 | 3 | 2 |
| they31 | 12 | 2 | 0 | 5 | 0 | 5 | 1 |
| they32 | 9 | 17 | 0 | 3 | 2 | 5 | 3 |
| they33 | 7 | 6 | 0 | 3 | 2 | 1 | 3 |
| they34 | 7 | 9 | 0 | 0 | 0 | 0 | 0 |
| they35 | 20 | 4 | 0 | 4 | 6 | 3 | 2 |
| they36 | 12 | 4 | 0 | 1 | 1 | 1 | 4 |
| they37 | 1 | 11 | 0 | 2 | 0 | 0 | 1 |
| they38 | 10 | 3 | 0 | 1 | 0 | 2 | 0 |
| they39 | 6 | 0 | 0 | 0 | 2 | 3 | 0 |
| they40 | 11 | 11 | 0 | 1 | 0 | 2 | 4 |
| they41 | 0 | 1 | 0 | 1 | 0 | 0 | 3 |
| they42 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| they43 | 10 | 0 | 2 | 1 | 1 | 3 | 0 |
| they44 | 11 | 31 | 0 | 3 | 2 | 2 | 1 |
| they45 | 12 | 1 | 1 | 2 | 1 | 3 | 2 |
| they46 | 12 | 0 | 0 | 1 | 1 | 0 | 3 |
| they47 | 11 | 4 | 2 | 0 | 1 | 1 | 6 |
| they48 | 7 | 2 | 0 | 1 | 0 | 0 | 5 |
| they49 | 20 | 0 | 0 | 1 | 1 | 3 | 2 |
| they50 | 10 | 0 | 0 | 1 | 0 | 4 | 0 |
| they51 | 5 | 2 | 0 | 0 | 0 | 0 | 5 |
| they52 | 3 | 6 | 0 | 0 | 0 | 0 | 2 |
| they53 | 11 | 9 | 0 | 4 | 8 | 2 | 6 |
| they54 | 4 | 0 | 1 | 0 | 0 | 0 | 0 |
| they55 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| they56 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |


## Validation and handoff

- Full unified build passed for both SDK DLLs and paired runtime; client API 10 / renderer API 4 unchanged. Six renderer tests passed as part of the build.
- Content audit passed for all 59 maps. Migration assertions preserved every entity property except the intended classname substitutions, with identical non-entity BSP lumps. A second audit reported zero legacy conversions and zero duplicates.
- All roster model references resolve through HungerRedux or the declared valve fallback. The .308 and Deagle ammo models have distinct rifle/revolver texture payloads.
- 25-second feature smoke passed on they23, including Spawn Server, geometry rebuild and client connection. The eight-second campaign sweep was cancelled because its early logs showed shutdown before map loading; it is not an all-map runtime pass. Full progression/pickup interaction testing remains a playthrough task.
- Retained in polish at user request; no finish, release, preprod staging or promotion.

Re-run the read-only audit with Python: `tools/audit_map_roster.py <feature-runtime>/HungerRedux/maps <output.json>`. Use `--apply` only when migrating newly imported maps.

## Crates and editor follow-up

Audited all 165 loot-bearing breakables, including inherited func_pushable drops. Eleven duplicate drop IDs across nine affected maps were normalized to their first canonical SDK slot; one invalid they51 value became explicit no-drop. All actual loot, entity counts, unrelated keys and non-entity BSP lumps are unchanged. The audit now reads the SDK drop table and reports resolved loot entities as well as numeric slots.

TheyHungerRedux.fgd is now self-contained: 136 concrete entities, covering all campaign placements and maker children, the complete current weapon/item/ammo roster, and the compile-time info_null helper. All inherited definitions and studio model paths resolve. Removed 114 obsolete legacy definitions and the redundant TheyHungerReduxLegacy.fgd. Fixed the missing opening bracket in monster_zombie and the .308 preview model. Crate choices contain one entry per supported roster drop, with original SDK numbers retained; duplicate compatibility slots and unused armor batteries are omitted from the editor palette.

Newbspguy now loads only the polish FGD; game, map-directory and resource paths also point to polish. Unrelated editor settings were preserved, with the previous configuration saved under work/polish/.state/bspguy-before.ini. Validation covered FGD delimiters, unique names, inheritance, model paths, complete map coverage and each crate choice against SDK behavior. The editor UI was not launched. No game-code changes in this follow-up, so no rebuild was needed; no release was made.

