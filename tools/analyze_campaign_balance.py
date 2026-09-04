#!/usr/bin/env python3
"""Extract campaign combat-economy data from GoldSrc BSP entity lumps."""

from __future__ import annotations

import argparse
import collections
import json
import re
import struct
from pathlib import Path


ENTITY_RE = re.compile(r"\{(.*?)\}", re.S)
PAIR_RE = re.compile(r'"([^"]*)"\s*"([^"]*)"')

HOSTILES = {
    "monster_alien_grunt": "A.Grunt",
    "monster_alien_slave": "Vort",
    "monster_apache": "Apache",
    "monster_barnacle": "Barnacle",
    "monster_bullchicken": "Bullsquid",
    "monster_headcrab": "Headcrab",
    "monster_houndeye": "Houndeye",
    "monster_human_grunt": "Soldier",
    "monster_ichthyosaur": "Ichthy",
    "monster_leech": "Leech",
    "monster_snark": "Snark",
    "monster_th_babykelly": "BabyKelly",
    "monster_th_boss": "Boss",
    "monster_th_chicken": "Chicken",
    "monster_th_cyberfranklin": "Franklin",
    "monster_th_megasquid": "MegaSquid",
    "monster_th_zombiebull": "ZombieBull",
    "monster_zombie": "Zombie",
    "monster_zombie_fresh": "FreshZombie",
    "einar_hand": "Hand",
}

AMMO = {
    "ammo_9mmclip": ("9mm", 20),
    "ammo_glockclip": ("9mm", 20),
    "ammo_9mmbox": ("9mm", 50),
    "ammo_th_ap9": ("9mm", 30),
    "ammo_357": (".50AE", 7),
    "ammo_th_taurus": ("5.7mm", 20),
    "ammo_nails": ("5.7mm", 20),
    "ammo_9mmAR": ("5.56mm", 30),
    "ammo_mp5clip": ("5.56mm", 30),
    "ammo_einar1": ("5.56mm", 20),
    "ammo_buckshot": ("12ga", 12),
    "ammo_shells": ("12ga", 12),
    "ammo_th_sniper": (".308", 5),
    "ammo_crossbow": ("bolt", 5),
    "ammo_gaussclip": ("battery", 6),
    "ammo_chainsawfuel": ("fuel", 20),
}

WEAPONS = {
    "weapon_crowbar": ("Umbrella", 0),
    "weapon_umbrella": ("Umbrella", 0),
    "weapon_th_shovel": ("Valve bat", 0),
    "weapon_valvebat": ("Valve bat", 0),
    "weapon_knife": ("Knife", 0),
    "weapon_chainsaw": ("Chainsaw", 25),
    "weapon_glock": ("Beretta", 30),
    "weapon_9mmhandgun": ("Beretta", 30),
    "weapon_357": ("Deagle", 14),
    "weapon_python": ("Deagle", 14),
    "weapon_th_ap9": ("Uzi", 60),
    "weapon_th_taurus": ("Fiveseven", 40),
    "weapon_9mmAR": ("M4A1", 60),
    "weapon_mp5": ("M4A1", 60),
    "weapon_shotgun": ("Mossberg", 16),
    "weapon_th_sniper": ("AWP", 5),
    "weapon_einar1": ("G3SG1", 40),
    "weapon_crossbow": ("Scout", 10),
    "weapon_gauss": ("Tesla", 12),
    "weapon_th_chaingun": ("M60", 100),
}

ITEMS = {
    "item_healthkit": "Adrenaline",
    "weapon_th_medkit": "Adrenaline",
    "weapon_syringe": "Adrenaline",
    "weapon_handgrenade": "Grenade",
    "weapon_satchel": "Grenade",
    "weapon_dynamite": "Grenade",
    "weapon_tnt": "Grenade",
    "weapon_c4": "Grenade",
    "weapon_tripmine": "Grenade",
    "weapon_rpg": "Grenade",
    "ammo_ARgrenades": "Grenade",
    "ammo_mp5grenades": "Grenade",
    "ammo_rpgclip": "Grenade",
    "ammo_detpack": "Grenade",
    "weapon_snark": "Evil Rat",
    "weapon_rat": "Evil Rat",
}

AMMO_ORDER = ["9mm", ".50AE", "5.7mm", "5.56mm", "12ga", ".308", "bolt", "battery", "fuel"]


def read_entities(path: Path) -> list[dict[str, str]]:
    data = path.read_bytes()
    if len(data) < 12:
        raise ValueError(f"short BSP header: {path}")
    version, offset, length = struct.unpack_from("<iii", data, 0)
    if version not in (29, 30):
        raise ValueError(f"unsupported BSP version {version}: {path}")
    text = data[offset : offset + length].decode("latin-1", "replace")
    return [dict(PAIR_RE.findall(match.group(1))) for match in ENTITY_RE.finditer(text)]


def map_number(name: str) -> int:
    match = re.fullmatch(r"they(\d+)(a?)", name)
    return int(match.group(1)) if match else 10_000


def episode(name: str) -> int:
    number = map_number(name)
    if number <= 15:
        return 1
    if number <= 29:
        return 2
    return 3


def integer(entity: dict[str, str], key: str, default: int = 0) -> int:
    try:
        return int(float(entity.get(key, str(default))))
    except ValueError:
        return default


def hostile_name(entity: dict[str, str]) -> str | None:
    classname = entity.get("classname", "")
    if classname == "monster_barney" and integer(entity, "spawnflags") & 64:
        return "ZombieCop"
    if classname == "monster_grunt_repel":
        return "Soldier"
    return HOSTILES.get(classname)


def weapon_drop(entity: dict[str, str]) -> tuple[str, int, str] | None:
    classname = entity.get("classname", "")
    if classname == "monster_barney":
        return ("Beretta", 30, "9mm")
    if classname in ("monster_human_grunt", "monster_grunt_repel"):
        weapons = integer(entity, "weapons", 0)
        if weapons & 8:
            return ("Mossberg", 16, "12ga")
        return ("M4A1", 60, "5.56mm")
    return None


def summarize(counter: collections.Counter[str], limit: int = 5) -> str:
    if not counter:
        return "—"
    parts = [f"{name}×{count}" for name, count in counter.most_common(limit)]
    if len(counter) > limit:
        parts.append(f"+{len(counter) - limit} types")
    return ", ".join(parts)


def analyze_map(path: Path) -> dict:
    entities = read_entities(path)
    hostile_mix: collections.Counter[str] = collections.Counter()
    finite_maker_mix: collections.Counter[str] = collections.Counter()
    infinite_makers: collections.Counter[str] = collections.Counter()
    ammo_packs: collections.Counter[str] = collections.Counter()
    ammo_units: collections.Counter[str] = collections.Counter()
    weapon_pickups: collections.Counter[str] = collections.Counter()
    weapon_ammo: collections.Counter[str] = collections.Counter()
    items: collections.Counter[str] = collections.Counter()
    hostile_drops: collections.Counter[str] = collections.Counter()
    hostile_drop_ammo: collections.Counter[str] = collections.Counter()
    ally_drops: collections.Counter[str] = collections.Counter()

    for entity in entities:
        classname = entity.get("classname", "")
        if classname == "monstermaker":
            child = entity.get("monstertype", "")
            label = HOSTILES.get(child)
            count = integer(entity, "monstercount", 1)
            if child == "monster_barney":
                label = None
                if count > 0:
                    ally_drops["Beretta"] += count
            if label:
                if count < 0:
                    infinite_makers[label] += 1
                else:
                    finite_maker_mix[label] += count
                    if child == "monster_human_grunt":
                        hostile_drops["M4A1"] += count
                        hostile_drop_ammo["5.56mm"] += 60 * count
            continue

        label = hostile_name(entity)
        if label:
            hostile_mix[label] += 1
            drop = weapon_drop(entity)
            if drop:
                weapon, rounds, ammo = drop
                hostile_drops[weapon] += 1
                hostile_drop_ammo[ammo] += rounds
                if classname in ("monster_human_grunt", "monster_grunt_repel") and integer(entity, "weapons", 0) & 4:
                    hostile_drops["Grenade"] += 1
        elif classname == "monster_barney":
            ally_drops["Beretta"] += 1

        if classname in AMMO:
            ammo, units = AMMO[classname]
            ammo_packs[ammo] += 1
            ammo_units[ammo] += units
        if classname in WEAPONS:
            weapon, loaded = WEAPONS[classname]
            weapon_pickups[weapon] += 1
            if loaded:
                ammo = {
                    "Chainsaw": "fuel", "Beretta": "9mm", "Deagle": ".50AE", "Uzi": "9mm",
                    "Fiveseven": "5.7mm", "M4A1": "5.56mm", "Mossberg": "12ga", "AWP": ".308",
                    "G3SG1": "5.56mm", "Scout": "bolt", "Tesla": "battery", "M60": "5.56mm",
                }[weapon]
                weapon_ammo[ammo] += loaded
        if classname in ITEMS:
            items[ITEMS[classname]] += 1

    combined_mix = hostile_mix + finite_maker_mix
    return {
        "map": path.stem,
        "episode": episode(path.stem),
        "placed_hostiles": sum(hostile_mix.values()),
        "finite_spawns": sum(finite_maker_mix.values()),
        "hostile_mix": dict(combined_mix),
        "infinite_makers": dict(infinite_makers),
        "ammo_packs": dict(ammo_packs),
        "ammo_units": dict(ammo_units),
        "weapon_pickups": dict(weapon_pickups),
        "weapon_ammo": dict(weapon_ammo),
        "items": dict(items),
        "hostile_drops": dict(hostile_drops),
        "hostile_drop_ammo": dict(hostile_drop_ammo),
        "ally_drops": dict(ally_drops),
    }


def compact_ammo(row: dict) -> str:
    result = []
    for ammo in AMMO_ORDER:
        packs = row["ammo_packs"].get(ammo, 0)
        if packs:
            result.append(f"{ammo}×{packs}/{row['ammo_units'][ammo]}")
    return ", ".join(result) or "—"


def report(rows: list[dict]) -> str:
    out = [
        "# Campaign combat-economy audit",
        "",
        "Generated from the entity lumps of the shipped campaign BSPs. Counts are static design exposure, not a claim that every optional enemy or pickup is encountered. `Ammo` is shown as `type×packs/rounds`. Finite monster-maker output is included in `Enemies`; infinite makers are listed separately and excluded from totals. `Drops` are deterministic loot from hostile soldiers/zombie cops if killed. Normal Barney drops are tracked separately because killing or losing allies is not assumed.",
        "",
        "## Per-map inventory",
        "",
        "| Map | Enemies | Mix | Infinite makers | Ammo | Weapons | Items | Hostile drops | Ally drop exposure |",
        "|---|---:|---|---|---|---|---|---|---|",
    ]
    for row in rows:
        enemies = row["placed_hostiles"] + row["finite_spawns"]
        inf = summarize(collections.Counter(row["infinite_makers"]), 3)
        out.append(
            "| {map} | {enemies} | {mix} | {inf} | {ammo} | {weapons} | {items} | {drops} | {allies} |".format(
                map=row["map"], enemies=enemies,
                mix=summarize(collections.Counter(row["hostile_mix"])), inf=inf,
                ammo=compact_ammo(row), weapons=summarize(collections.Counter(row["weapon_pickups"])),
                items=summarize(collections.Counter(row["items"])),
                drops=summarize(collections.Counter(row["hostile_drops"])),
                allies=summarize(collections.Counter(row["ally_drops"])),
            )
        )

    out += ["", "## Episode totals", ""]
    for ep in (1, 2, 3):
        selected = [row for row in rows if row["episode"] == ep]
        enemies = sum(row["placed_hostiles"] + row["finite_spawns"] for row in selected)
        infinite = sum(sum(row["infinite_makers"].values()) for row in selected)
        ammo_packs = sum((collections.Counter(row["ammo_packs"]) for row in selected), collections.Counter())
        ammo_units = sum((collections.Counter(row["ammo_units"]) for row in selected), collections.Counter())
        hostile_mix = sum((collections.Counter(row["hostile_mix"]) for row in selected), collections.Counter())
        weapon_ammo = sum((collections.Counter(row["weapon_ammo"]) for row in selected), collections.Counter())
        drop_ammo = sum((collections.Counter(row["hostile_drop_ammo"]) for row in selected), collections.Counter())
        items = sum((collections.Counter(row["items"]) for row in selected), collections.Counter())
        weapons = sum((collections.Counter(row["weapon_pickups"]) for row in selected), collections.Counter())
        out += [
            f"### Episode {ep}", "",
            f"- Maps: {selected[0]['map']}–{selected[-1]['map']}; {enemies} finite hostile encounters plus {infinite} infinite hostile maker sources.",
            f"- Enemy mix: {summarize(hostile_mix, 30)}.",
            f"- Fixed loose ammo: {summarize(ammo_packs, 20)}; rounds: {summarize(ammo_units, 20)}.",
            f"- Weapon pickups: {summarize(weapons, 20)}; their starting ammo: {summarize(weapon_ammo, 20)}.",
            f"- Deterministic hostile-drop ammo exposure: {summarize(drop_ammo, 20)}.",
            f"- Quick items: {summarize(items, 20)}.",
            "",
        ]
    return "\n".join(out)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, required=True)
    parser.add_argument("--maps", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    project = json.loads(args.project.read_text(encoding="utf-8"))
    names = [name for name in project["releasePolicy"]["campaignMaps"] if name.startswith("they")]
    rows = [analyze_map(args.maps / f"{name}.bsp") for name in names]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(report(rows) + "\n", encoding="utf-8")
    if args.json:
        args.json.write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
