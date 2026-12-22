"""Normalize GoldSrc BSP roster aliases without changing non-entity lumps.

Read-only by default. --apply rewrites entity values and removes only identical
unlinked pickups (same keys, including origin, after classname normalization).
Outputs JSON with direct placements, maker budgets and breakable loot separately.
"""
import argparse
import collections
import json
from pathlib import Path
import re
import struct


def entities(data):
    offset, length = struct.unpack_from('<ii', data, 4)
    text = data[offset:offset + length].rstrip(b'\0').decode('latin1')
    blocks = list(re.finditer(r'\{[^{}]*\}', text))
    parsed = [dict(re.findall(r'"([^"\n]*)"\s*"([^"\n]*)"', b[0])) for b in blocks]
    return text, blocks, parsed


def breakable_slots():
    source = (Path(__file__).resolve().parents[1] / 'dlls/func_break.cpp').read_text()
    table = source.split('pSpawnObjects[] =', 1)[1].split('};', 1)[0]
    return [value.strip('"') for value in re.findall(r'^\s*(NULL|"[^"]+")\s*,', table, re.M)]


def normalize_drop(value, slots):
    # Match the SDK's atoi semantics. Invalid values already mean no drop.
    match = re.match(r'\s*([+-]?\d+)', value)
    index = int(match[1]) if match else 0
    return str(slots.index(slots[index])) if 0 < index < len(slots) else '0'


def rewrite(data, payload):
    assert struct.unpack_from('<i', data)[0] == 30, 'Expected GoldSrc BSP30'
    lumps = [struct.unpack_from('<ii', data, 4 + i * 8) for i in range(15)]
    start, length = lumps[0]
    end = (start + length + 3) & ~3
    assert all(n == 0 or o + n <= start or o >= end for o, n in lumps[1:])
    payload += b'\0'
    padded = payload + b'\0' * (-len(payload) % 4)
    delta = len(padded) - (end - start)
    out = bytearray(data[:start] + padded + data[end:])
    struct.pack_into('<ii', out, 4, start, len(payload))
    for i, (offset, size) in enumerate(lumps[1:], 1):
        shifted = offset + delta if offset >= end else offset
        struct.pack_into('<ii', out, 4 + i * 8, shifted, size)
        assert out[shifted:shifted + size] == data[offset:offset + size], (i, 'changed non-entity lump')
    return out


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('maps', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--apply', action='store_true')
    args = parser.parse_args()
    aliases = json.loads(Path(__file__).with_name('roster_aliases.json').read_text())
    aliases = {k.lower(): v for k, v in aliases.items()}
    slots = breakable_slots()
    report = {}
    pending = []
    for path in sorted(args.maps.glob('*.bsp')):
        data = path.read_bytes()
        text, blocks, original = entities(data)
        edits, seen, kept = [], set(), []
        conversions = collections.Counter()
        duplicates = []
        for index, (block, entity) in enumerate(zip(blocks, original)):
            normalized = {}
            for key, value in entity.items():
                # Class-valued keys and game_player_equip inventory keys only;
                # arbitrary target names/messages must remain untouched.
                newkey = aliases.get(key.lower(), key) if entity.get('classname') == 'game_player_equip' else key
                newvalue = aliases.get(value.lower(), value) if key in ('classname', 'monstertype') else value
                if key == 'spawnobject' and entity.get('classname') in ('func_breakable', 'func_pushable'):
                    newvalue = normalize_drop(value, slots)
                assert newkey not in normalized, 'Equipment alias collision requires manual review'
                normalized[newkey] = newvalue
                if (newkey, newvalue) != (key, value):
                    conversions[value if key == newkey else key] += 1
            cls = normalized.get('classname', '')
            pickup = cls.startswith(('weapon_', 'ammo_', 'item_'))
            signature = tuple(sorted(normalized.items()))
            linked = any(normalized.get(k) for k in ('target', 'targetname', 'killtarget', 'globalname'))
            if pickup and 'origin' in normalized and not linked and signature in seen:
                duplicates.append({'index': index, 'entity': normalized})
                edits.append((block.start(), block.end(), ''))
                continue
            if pickup and not linked:
                seen.add(signature)
            kept.append(normalized)
            if normalized != entity:
                edits.append((block.start(), block.end(), '{\n' + '\n'.join('"%s" "%s"' % pair for pair in normalized.items()) + '\n}'))
        for start, end, replacement in reversed(edits):
            text = text[:start] + replacement + text[end:]
        if edits:
            updated = rewrite(data, text.encode('latin1'))
            assert entities(updated)[2] == kept
            pending.append((path, updated))
        counts = collections.Counter(e.get('classname', '') for e in kept)
        makers = collections.Counter()
        unlimited = collections.Counter()
        loot = collections.Counter()
        for e in kept:
            if e.get('classname') == 'monstermaker':
                count = int(e.get('monstercount', '0'))
                (makers if count > 0 else unlimited)[e.get('monstertype', '')] += count if count > 0 else 1
            if e.get('classname') in ('func_breakable', 'func_pushable') and e.get('spawnobject', '0') != '0':
                loot[e['spawnobject']] += 1
        report[path.stem] = {'conversions': dict(conversions), 'duplicatesRemoved': duplicates,
            'placements': dict(sorted(counts.items())), 'finiteMakerBudget': dict(makers),
            'unlimitedMakers': dict(unlimited), 'breakableLootSlots': dict(loot),
            'breakableLootEntities': {slots[int(k)]: v for k, v in loot.items()}}
    # Validate the complete batch before modifying any map.
    if args.apply:
        for path, updated in pending:
            path.write_bytes(updated)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({'maps': len(report), 'converted': sum(sum(m['conversions'].values()) for m in report.values()),
        'duplicates': sum(len(m['duplicatesRemoved']) for m in report.values()), 'applied': args.apply}))


if __name__ == '__main__':
    main()
