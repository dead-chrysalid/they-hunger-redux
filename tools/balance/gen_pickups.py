"""Generate HungerRedux/pickups/<map>.txt: the item layout of every map.

The BSPs still place the old rosters (beretta, m4a1, awp, adrenaline...). The
game DLL (dlls/pickup_layout.cpp) drops those on a fresh map load and spawns
what these files list instead; func_breakable crates drop what the file says.

Placement reuses the mapper's spots: old pickups, crates, and corpses (dead
scientists, cops, soldiers) as extra loot spots. What goes where:

  * weapons follow PROGRESSION below, by hand: survival-horror order
    melee -> pistol -> shotgun / SMG -> Luger -> sniper / magnum, restarting at
    each weapon strip (they16, they30, they42);
  * ammo and medkits come from a budget per map: the enemies' total health on
    Normal times NORMAL_SUPPLY, paid in the ammo of the guns the player has by
    the end of that map; medkits one per MEDKIT_HP of enemy health;
  * Easy gets every Normal item plus easy-only extras, and the DLL scales each
    pickup by sk_ammo_pickup_scale (skill.cfg).

Run:  python tools/balance/gen_pickups.py [--content repos/content] [--report docs/balance-pickups.md]
"""
import argparse, collections, json, math, os, re, struct, sys

ORDER = ['thintro'] + ['they%d' % i for i in range(1, 31)] + ['they30a'] + ['they%d' % i for i in range(31, 57)]

# ---------------------------------------------------------------------------
# Weapon progression. Keys name a spot of the BSP: "<old classname>#<n>" is the
# n-th pickup of that class in the map, "crate:<old object>#<n>" the n-th crate
# dropping it, "<kind>@<entity index>" any spot by index. Values: the new item.
# Spots not named here go to the ammo/medkit pool.
PROGRESSION = {
    # Arc 1 (They Hunger 1): you start with nothing
    'they4':  {'weapon_umbrella#0': 'weapon_umbrella', 'weapon_beretta#0': 'weapon_colt1902'},
    'they6':  {'weapon_mossberg#0': 'weapon_winchester'},
    'they9':  {'weapon_m4a1#0': 'weapon_tommy'},
    'they10': {'weapon_beretta#0': 'weapon_luger'},
    'they12': {'weapon_deagle#0': 'weapon_webley'},
    # Arc 2 (They Hunger 2): stripped on arrival in they16, the cache waits by the start
    'they16': {'weapon_umbrella#0': 'weapon_umbrella', 'weapon_beretta#0': 'weapon_colt1902'},
    'they17': {'weapon_mossberg#0': 'weapon_winchester'},
    'they18': {'weapon_m4a1#0': 'weapon_tommy', 'weapon_valvebat#0': 'weapon_fireaxe'},
    'they19': {'weapon_beretta#0': 'weapon_luger'},
    'they20': {'weapon_g3sg1#0': 'weapon_k43'},
    'they23': {'weapon_awp#0': 'weapon_webley'},  # before the Zork pack
    # Arc 3 (They Hunger 3): stripped in they30
    'they30a': {'weapon_mossberg#0': 'weapon_colt1902', 'item_adrenaline#0': 'weapon_umbrella'},
    'they31': {'weapon_valvebat#0': 'weapon_fireaxe', 'weapon_fiveseven#0': 'weapon_winchester'},
    'they32': {'weapon_m4a1#0': 'weapon_tommy', 'weapon_awp#0': 'weapon_luger'},
    'they33': {'weapon_awp#0': 'weapon_k43'},
    'they35': {'weapon_chainsaw#0': 'weapon_chainsaw'},
    'they36': {'crate:weapon_deagle#0': 'weapon_webley'},
    # Arc 4: captured in they41/they42, everything is gone
    'they43': {'weapon_knife#0': 'weapon_umbrella', 'ammo_9mm#0': 'weapon_luger'},
    'they44': {'weapon_valvebat#0': 'weapon_fireaxe', 'weapon_mossberg#0': 'weapon_winchester'},
    'they45': {'weapon_awp#0': 'weapon_k43'},
    'they46': {'crate:item_grenade#0': 'weapon_pyramidaxe'},  # the great cleaver: only for crate smashers
    'they47': {'crate:weapon_uzi#0': 'weapon_tommy'},
    'they49': {'weapon_awp#0': 'weapon_webley'},
}
# maps where the player loses everything on arrival (weapons found later in the map still count)
STRIP_AT = {'thintro', 'they16', 'they30', 'they42'}
# spots that fail in game (pickups_report: inside solid or never landing): never used
BAD_SPOTS = {
    ('they5', (35, 152)), ('they16', (2726, -390)), ('they16', (2670, -194)), ('they31', (333, -194)),
    ('they35', (-638, 207)), ('they53', (-182, -765)), ('they53', (-138, -768)), ('they53', (-139, -791)),
    ('they9', (-2032, 3172)), ('they25', (1892, -2329)), ('they5', (109, 120)),
}
# maps whose pickups are lost before they can be used (the trap in they41)
LOST = {'they41': 'trap strips the player'}

# ---------------------------------------------------------------------------
# Economy (Normal)
NORMAL_SUPPLY = 0.45   # ammo damage placed per point of enemy health
EASY_EXTRA = 0.4       # easy-only pickups, as a share of the Normal ones
MEDKIT_HP = 1500       # one medkit (Normal) per this much enemy health
TNT_KEEP = 0.5         # share of old explosive spots that keep a TNT on Normal

ENEMY_HP = {  # Normal health (skill.cfg); 0 = not an enemy
    'monster_zombie': 100, 'monster_zombie_fresh': 120, 'monster_headcrab': 20, 'monster_houndeye': 110,
    'monster_human_grunt': 130, 'monster_grunt_repel': 130, 'monster_alien_grunt': 500, 'monster_alien_slave': 100,
    'monster_bullchicken': 160, 'monster_th_chicken': 20, 'monster_th_zombiebull': 450, 'monster_th_babykelly': 75,
    'monster_th_megasquid': 800, 'monster_th_cyberfranklin': 1800, 'monster_th_boss': 3000, 'monster_ichthyosaur': 240,
    'monster_leech': 4, 'monster_snark': 4, 'monster_barnacle': 45, 'einar_hand': 45,
    'monster_barney': 90,  # only zombie cops (spawnflag 64) count
}
# ammo pickup -> (gun that uses it, Normal damage it is worth)
AMMO = {
    'ammo_9mm': ('9mm', 10 * 12), 'ammo_9mm_box': ('9mm', 20 * 12), 'ammo_12ga': ('weapon_winchester', 5 * 8 * 10 * 0.7),
    'ammo_45acp': ('weapon_tommy', 20 * 11), 'ammo_455': ('weapon_webley', 4 * 75), 'ammo_792mm': ('weapon_k43', 5 * 70),
    'ammo_fuel': ('weapon_chainsaw', 250),
}
AMMO_WEIGHT = {'ammo_9mm': 4, 'ammo_12ga': 3, 'ammo_45acp': 2, 'ammo_455': 2, 'ammo_792mm': 2, 'ammo_fuel': 2}
OLD_CRATE = [None, "item_battery", "item_adrenaline", "weapon_beretta", "ammo_9mm", "weapon_m4a1", "ammo_556x45mm",
             "item_grenade", "weapon_mossberg", "ammo_12ga", "weapon_scout", "ammo_bolt", "weapon_deagle", "ammo_50ae",
             "item_grenade", "item_grenade", "ammo_battery", "item_grenade", "item_grenade", "item_grenade",
             "item_evilrat", "weapon_tesla", "weapon_g3sg1", "ammo_308win", "weapon_chainsaw", "weapon_uzi",
             "ammo_9mm_uzi", "weapon_valvebat", "weapon_fiveseven", "ammo_57x28mm", "weapon_m60", "item_adrenaline",
             "weapon_awp", "ammo_308win"]
PICKUP_PREFIX = ('weapon_', 'ammo_', 'item_adrenaline', 'item_healthkit', 'item_medkit', 'item_grenade', 'item_evilrat')


def read_entities(path):
    data = open(path, 'rb').read()
    offset, length = struct.unpack_from('<ii', data, 4)
    text = data[offset:offset + length].decode('latin-1')
    return [dict(re.findall(r'"([^"]*)"\s*"([^"]*)"', block)) for block in re.findall(r'\{([^}]*)\}', text)]


def vec(text):
    return tuple(float(v) for v in text.split()[:3])


def enemy_health(entities):
    total = 0.0
    counts = collections.Counter()
    for e in entities:
        cls = e.get('classname', '')
        count = 1
        if cls in ('monstermaker', 'squadmaker'):
            cls = e.get('monstertype', '')
            count = int(float(e.get('monstercount', '1') or 1))
            if count < 0:
                count = 5  # endless makers: assume a handful
        hp = ENEMY_HP.get(cls, 0)
        if cls == 'monster_barney' and not int(e.get('spawnflags', '0') or 0) & 64:
            hp = 0
        if hp:
            total += hp * count
            counts[cls] += count
    return total, counts


def collect_spots(entities):
    """Every place an item can go, in map order."""
    spots = []
    seen = collections.Counter()
    crate_models = set()  # a few maps reuse one brush model for stacked crates: one spot each
    for index, e in enumerate(entities):
        cls = e.get('classname', '')
        spot = None
        if cls.startswith(PICKUP_PREFIX) and e.get('origin'):
            spot = dict(kind='pick', old=cls, origin=vec(e['origin']))
            key = cls
        elif cls == 'func_breakable' and e.get('spawnobject', '0') not in ('0', '') and e.get('model') \
                and e['model'] not in crate_models:
            crate_models.add(e['model'])
            number = int(e['spawnobject'])
            old = OLD_CRATE[number] if number < len(OLD_CRATE) else 'item_adrenaline'
            spot = dict(kind='crate', old=old, model=e['model'])
            key = 'crate:' + old
        elif cls in ('monster_scientist_dead', 'monster_barney_dead', 'monster_hgrunt_dead') and e.get('origin'):
            o = vec(e['origin'])
            spot = dict(kind='corpse', old=cls, origin=(o[0], o[1], o[2] + 16))
            key = cls
        if not spot:
            continue
        spot['index'] = index
        spot['key'] = '%s#%d' % (key, seen[key])
        seen[key] += 1
        spot['yaw'] = float((e.get('angles') or '0 %s 0' % e.get('angle', '0')).split()[1]) if (e.get('angles') or e.get('angle')) else 0.0
        spot['target'] = e.get('target')
        spot['targetname'] = e.get('targetname')
        spots.append(spot)
    return spots


def owned_by_map(order):
    """Guns the player holds at the end of each map, following PROGRESSION and the strips."""
    owned, held = {}, set()
    for name in order:
        if name in STRIP_AT:
            held = set()
        for item in PROGRESSION.get(name, {}).values():
            held.add(item)
        owned[name] = set(held)
    return owned


def ammo_types(guns):
    types = []
    if guns & {'weapon_colt1902', 'weapon_luger'}:
        types.append('ammo_9mm')
    for ammo, (gun, _) in AMMO.items():
        if gun in guns and ammo not in types and ammo != 'ammo_9mm_box':
            types.append(ammo)
    return types


def pick_ammo(types, n, seed):
    """n ammo pickups spread over types by weight, deterministic."""
    weights = [AMMO_WEIGHT[t] for t in types]
    total = float(sum(weights))
    out, credit = [], [0.0] * len(types)
    for i in range(n):
        for k in range(len(types)):
            credit[k] += weights[k] / total
        k = max(range(len(types)), key=lambda j: (credit[j], -((j + seed) % len(types))))
        credit[k] -= 1.0
        out.append(types[k])
    return out


def plan_map(name, entities, guns, has_strip):
    spots = [s for s in collect_spots(entities)
             if s['kind'] == 'crate' or (name, (round(s['origin'][0]), round(s['origin'][1]))) not in BAD_SPOTS]
    hp, counts = enemy_health(entities)
    plan = PROGRESSION.get(name, {})
    entries = []  # (skill, spot, classname)
    used = set()
    for spot in spots:
        if spot['key'] in plan:
            entries.append(('all', spot, plan[spot['key']]))
            used.add(id(spot))
    unknown = set(plan) - {s['key'] for s in spots}
    if unknown:
        raise SystemExit('%s: no spot %s' % (name, sorted(unknown)))

    free = [s for s in spots if id(s) not in used]
    # TNT on half the old explosive spots (all of them on Easy)
    explosive = [s for s in free if s['old'] == 'item_grenade']
    zorks = counts.get('monster_alien_grunt', 0)
    keep = int(math.ceil(len(explosive) * TNT_KEEP)) if explosive else 0
    for i, spot in enumerate(explosive):
        entries.append(('all' if i < keep else 'easy', spot, 'weapon_tnt'))
        used.add(id(spot))

    free = [s for s in spots if id(s) not in used]
    types = ammo_types(guns)
    budget = hp * NORMAL_SUPPLY if name not in LOST else 0
    meds_normal = int(round(hp / MEDKIT_HP)) if name not in LOST else 0
    if counts.get('monster_alien_grunt', 0) >= 3:
        meds_normal += 1  # a Zork pack hurts
    ammo_normal = 0
    if types and budget > 0:
        mean = sum(AMMO[t][1] for t in types) / len(types)
        ammo_normal = int(round(budget / mean))

    # spot preference: medkits on old medkit spots, ammo on old ammo/weapon spots, then crates, then corpses
    def rank(spot, want):
        old = spot['old']
        med_old = old in ('item_adrenaline', 'item_healthkit', 'item_medkit')
        base = {'pick': 0, 'crate': 1, 'corpse': 2}[spot['kind']]
        match = (med_old if want == 'med' else not med_old) and spot['kind'] != 'corpse'
        named = 0 if spot['kind'] == 'pick' and (spot['target'] or spot['targetname']) else 1
        return (named, 0 if match else 1, base, spot['index'])

    entries_normal = []
    for want, n in (('med', meds_normal), ('ammo', ammo_normal)):
        pool = sorted([s for s in spots if id(s) not in used], key=lambda s: rank(s, want))
        take = pool[:n]
        overflow = n - len(take)
        for spot in take:
            used.add(id(spot))
            entries_normal.append((want, spot))
        if want == 'ammo' and overflow > 0:
            # more ammo than spots: upgrade 9mm magazines to boxes, then stack on crates/spots twice
            for i in range(overflow):
                entries_normal.append(('ammo+', None))
    ammo_list = pick_ammo(types, sum(1 for w, _ in entries_normal if w.startswith('ammo')), len(name)) if types else []
    boxes = sum(1 for w, _ in entries_normal if w == 'ammo+')
    ai = 0
    for want, spot in entries_normal:
        if want == 'med':
            entries.append(('all', spot, 'item_medkit'))
        elif want == 'ammo':
            item = ammo_list[ai]
            ai += 1
            if boxes and item == 'ammo_9mm':
                item, boxes = 'ammo_9mm_box', boxes - 1
            entries.append(('all', spot, item))
    # Easy: extras on what is left, roughly EASY_EXTRA of the Normal count, at least one medkit if any enemies
    rest = sorted([s for s in spots if id(s) not in used], key=lambda s: (s['kind'] == 'crate', s['index']))
    easy_n = int(math.ceil((meds_normal + ammo_normal) * EASY_EXTRA))
    easy_meds = 1 if hp > 300 and rest else 0
    easy_ammo = pick_ammo(types, max(0, easy_n - easy_meds), len(name) + 1) if types else []
    for spot in rest[:easy_meds]:
        entries.append(('easy', spot, 'item_medkit'))
        used.add(id(spot))
    for spot, item in zip(rest[easy_meds:], easy_ammo):
        entries.append(('easy', spot, item))
        used.add(id(spot))
    # scripted pickups (target=) must stay
    for spot in spots:
        if spot['kind'] == 'pick' and (spot['target'] or spot['targetname']) and id(spot) not in used:
            entries.append(('all', spot, 'item_medkit'))
            used.add(id(spot))
    stats = dict(hp=hp, counts=counts, guns=sorted(guns), meds=meds_normal, ammo=ammo_normal,
                 spots=len(spots), easy=sum(1 for e in entries if e[0] == 'easy'))
    return spots, entries, stats


def write_layout(path, name, spots, entries, stats):
    lines = ['// %s pickups, generated by tools/balance/gen_pickups.py (orchestration repo): edit the plan there.' % name,
             '// enemy health (Normal) %d; guns by the end of the map: %s' % (stats['hp'], ', '.join(g.replace('weapon_', '') for g in stats['guns']) or 'none'),
             '// <skill> <classname> <x> <y> <z> [yaw] [target=] [targetname=]   |   <skill> crate <*model> <classname|none>']
    crates_done = set()
    for skill, spot, item in sorted(entries, key=lambda e: (e[1]['index'], e[0])):
        if spot['kind'] == 'crate':
            lines.append('%-6s crate %s %s   // was %s' % (skill, spot['model'], item, spot['old']))
            crates_done.add(spot['model'])
            continue
        x, y, z = spot['origin']
        extra = ''
        if spot['target']:
            extra += ' target=' + spot['target']
        if spot['targetname']:
            extra += ' targetname=' + spot['targetname']
        lines.append('%-6s %-18s %g %g %g %g%s   // %s' % (skill, item, x, y, z, spot['yaw'], extra,
                                                       'corpse' if spot['kind'] == 'corpse' else 'was ' + spot['old']))
    # crates that drop nothing now; a crate can hold one item per skill, Easy fills an empty Normal crate
    for spot in spots:
        if spot['kind'] == 'crate' and spot['model'] not in crates_done:
            lines.append('all    crate %s none   // was %s' % (spot['model'], spot['old']))
    open(path, 'w', newline='\n').write('\n'.join(lines) + '\n')


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser()
    ap.add_argument('--content', default=os.path.join(root, 'repos', 'content'))
    ap.add_argument('--report', default=None)
    args = ap.parse_args()
    maps = os.path.join(args.content, 'HungerRedux', 'maps')
    out = os.path.join(args.content, 'HungerRedux', 'pickups')
    os.makedirs(out, exist_ok=True)
    owned = owned_by_map(ORDER)
    report = ['| map | enemy HP | guns held | Normal: meds / ammo | Easy extras | new weapons |', '|---|---|---|---|---|---|']
    totals = collections.Counter()
    for name in ORDER:
        entities = read_entities(os.path.join(maps, name + '.bsp'))
        spots, entries, stats = plan_map(name, entities, owned[name], name in STRIP_AT)
        crate_skills = collections.defaultdict(set)
        for skill, spot, item in entries:
            if spot['kind'] == 'crate':
                crate_skills[spot['model']].add(skill)
        # one crate keeps one entry per skill: an "all" crate must not get an easy item too
        for model, skills in crate_skills.items():
            assert not ('all' in skills and len(skills) > 1), (name, model)
        write_layout(os.path.join(out, name + '.txt'), name, spots, entries, stats)
        new = [v.replace('weapon_', '') for v in PROGRESSION.get(name, {}).values()]
        for skill, spot, item in entries:
            totals[(skill, item)] += 1
        report.append('| %s | %d | %s | %d / %d | %d | %s |' % (name, stats['hp'], ', '.join(g.replace('weapon_', '') for g in stats['guns']),
                                                         stats['meds'], stats['ammo'], stats['easy'], ', '.join(new)))
    report.append('')
    report.append('Totals (all = both difficulties):')
    for (skill, item), n in sorted(totals.items()):
        report.append('- %s %s: %d' % (skill, item, n))
    if args.report:
        open(args.report, 'w', newline='\n').write('\n'.join(report) + '\n')
    else:
        print('\n'.join(report))


if __name__ == '__main__':
    main()
