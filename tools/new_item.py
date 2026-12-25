"""Adds an item or a weapon to the game, with everything that belongs to it, and checks that nothing is missing.

    python tools/new_item.py item <key> --name "Fuse" --about "A thick glass fuse." [--model file.glb]
    python tools/new_item.py weapon <key> --like tnt --name "Smoke bomb" --about "..."     thrown: writes sdk/dlls/<key>.cpp, a working weapon to change
    python tools/new_item.py weapon <key> --like luger --name "Mauser" --about "..."       a gun or something to hit with: a row in weapon_arsenal.cpp
    python tools/new_item.py icon <key> [--roll 30] [--rot x,y,z] [--metal 0.3]            pictures of the inventory, from the model
    python tools/new_item.py check [game folder]                                           what is missing? regress.py runs it, too

What a new thing gets by itself, from its row in sdk/game_shared/inventory_shared.h:
taken with the use key, outline, falls to the ground, loaded with the map, "give all" (impulse 101), sprint pose, the lists in F10.
docs/adding-items.md says the rest. Pictures and models go to work/maps/extra (not in the public repository).
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
ROOT = next((p for p in (HERE, *HERE.parents) if (p / 'work/active-feature.json').exists()), HERE)
EXTRA = Path(os.environ.get('MEGA_EXTRA') or ROOT / 'work/maps/extra') / 'HungerRedux'
CONTENT = ROOT / 'repos/content'
TABLE = HERE / 'sdk/game_shared/inventory_shared.h'
DLLS = HERE / 'sdk/dlls'
BLENDER = os.environ.get('BLENDER') or str(ROOT.parents[1] / 'Blender 5.2.2/blender.exe')
ICON, SPIN = (192, 256), (2048, 1024)     # SPIN: 32 frames of 256, 8 in a row. hud_inventory.cpp reads exactly that


def read(p):
    s = open(p, encoding='latin1', newline='').read()
    return s.replace('\r\n', '\n'), '\r\n' in s


def write(p, s, crlf):
    open(p, 'w', encoding='latin1', newline='').write(s.replace('\n', '\r\n') if crlf else s)


def edit(p, *rules):
    s, crlf = read(p)
    for a, b in rules:
        assert s.count(a) == 1, f'{p.name}: expected once, found {s.count(a)} times: {a[:70]!r}'
        s = s.replace(a, b)
    write(p, s, crlf)
    print('  changed', p.relative_to(HERE).as_posix())


def table():
    s, _ = read(TABLE)
    row = re.compile(r'\{ (INV_\w+), INV_CAT_(\w+), INV_KIND_(\w+), "([^"]*)", (-?\d+),\s*"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)", "([^"]*)", (true|false)(?:, "([^"]*)")? \}')
    keys = 'id category kind key quick name about art bindable ammo'.split()
    return [dict(zip(keys, m.groups())) for m in row.finditer(s) if m[1] != 'INV_NONE']


def weapon_models(classname):
    """the view and the world model of a weapon, from its source"""
    s, _ = read(DLLS / 'weapon_arsenal.cpp')
    m = re.search(r'\{ "%s", (WEAPON_\w+),.*?"(models/weapons/view/[^"]+)", "(models/weapons/world/[^"]+)"' % classname, s, re.S)
    if m:
        return m[2], m[3]
    for p in DLLS.glob('*.cpp'):
        s, _ = read(p)
        if re.search(r'LINK_ENTITY_TO_CLASS\(\s*%s,' % classname, s) and 'weapon_arsenal' not in p.name:
            m = [re.search(r'"(models/weapons/%s/[^"]+)"' % k, s) for k in ('view', 'world')]
            if all(m):
                return m[0][1], m[1][1]
    return None


def folders(game=None):
    """where content can be: a game folder, or the places it is made of"""
    if game:
        return [Path(game) / 'HungerRedux' if (Path(game) / 'HungerRedux').exists() else Path(game)]
    return [EXTRA, *sorted((CONTENT / '.workspace/mapsrc').glob('*/files/HungerRedux')), CONTENT / 'HungerRedux']


def find(name, places):
    return [p / name for p in places if (p / name).is_file()]


# ---------------------------------------------------------------------------------------------------- check
def check(game=None):
    from PIL import Image
    places, bad = folders(game), []
    items = table()
    enum = re.findall(r'^\t(INV_\w+)[ ,=]', read(TABLE)[0].split('enum InventoryItemId')[1].split('};')[0], re.M)
    if [i['id'] for i in items] != [e for e in enum if e not in ('INV_NONE', 'INV_COUNT')]:
        bad.append('inventory_shared.h: the rows of the table and the enum are not in the same order')
    if len({(i['kind'], i['key']) for i in items}) != len(items):
        bad.append('inventory_shared.h: a key is used twice')
    linked, cmake = {}, read(DLLS / 'CMakeLists.txt')[0]
    for p in DLLS.glob('*.cpp'):
        for name in re.findall(r'LINK_ENTITY_TO_CLASS\(\s*(\w+)', read(p)[0]):
            linked[name] = p
    ids = dict(re.findall(r'#define (WEAPON_\w+)\s+(\w+)', read(DLLS / 'weapons.h')[0]))
    used = {}
    hud = find('sprites/hud.json', places)
    icons = json.load(open(hud[0], encoding='utf-8')).get('weapons', {}) if hud else {}
    if not hud:
        bad.append('sprites/hud.json is missing')

    for i in items:
        who = f"{i['name']} ({i['key'] or i['id']})"
        for file, sizes in ((f"gfx/inventory/{i['art']}.png", [(s, s) for s in ICON]), (f"gfx/inventory/{i['art']}_spin.png", [SPIN])):
            found = find(file, places)
            if not found:
                bad.append(f'{who}: no picture {file}. Make it: new_item.py icon {i["art"]}')
            for f in found:
                size = Image.open(f).size
                if size not in sizes:
                    bad.append(f'{who}: {f} is {size[0]}x{size[1]}, not {sizes[-1][0]}x{sizes[-1][1]}. Make it again: new_item.py icon {i["art"]}')
        if i['kind'] == 'KEY':
            if f"item_{i['key']}" not in linked:
                bad.append(f"{who}: LINK_ENTITY_TO_CLASS( item_{i['key']}, CItemInventory ) is missing in inventory.cpp")
            if not any(find(f"models/items/{i['key']}.{e}", places) for e in ('glb', 'mdl')):
                bad.append(f"{who}: no model models/items/{i['key']}.glb")
        if i['kind'] == 'WEAPON':
            if i['key'] not in linked:
                bad.append(f"{who}: no LINK_ENTITY_TO_CLASS for it")
                continue
            if linked[i['key']].name not in cmake:
                bad.append(f"{who}: {linked[i['key']].name} is not in sdk/dlls/CMakeLists.txt")
            models = weapon_models(i['key'])
            for m in models or ():
                if not find(m, places):
                    bad.append(f'{who}: no model {m}')
            if not models:
                bad.append(f'{who}: its source names no view and world model')
            icon = icons.get(i['key'], {}).get('icon', {}).get('path')
            if not icon or not find(icon, places):
                bad.append(f'{who}: no icon in sprites/hud.json, or its picture is missing')
            n = weapon_id(i['key'], linked[i['key']])
            while n in ids and not ids[n].isdigit():
                n = ids[n]
            n = ids.get(n, n)
            if n in used:
                bad.append(f'{who} has the same number as {used[n]} ({n}, weapons.h)')
            used[n] = who
            source = read(linked[i['key']])[0]
            if i['ammo'] and not ('ShowInHand(' in source and 'm_fWasSprinting' in source):
                bad.append(f"{who}: is thrown, but {linked[i['key']].name} does not use ShowInHand and m_fWasSprinting (see tools/templates/thrown_weapon.cpp)")
    for b in bad:
        print('MISSING', b)
    print(f'{len(items)} items and weapons,', f'{len(bad)} things missing' if bad else 'nothing missing')
    return bad


def weapon_id(classname, source):
    s = read(source)[0]
    m = re.search(r'\{ "%s", (WEAPON_\w+),' % classname, s) or re.search(r'm_iId = (WEAPON_\w+)', s)
    return m[1] if m else classname


# ---------------------------------------------------------------------------------------------------- pictures
def icon(art, rot=None, roll=0.0, metal=.3, model=None):
    items = {i['art']: i for i in table()}
    i = items.get(art) or sys.exit(f'no item has the pictures "{art}"')
    places = folders()
    if not model:
        name = weapon_models(i['key'])[1] if i['kind'] == 'WEAPON' else f"models/items/{i['key']}.glb"
        found = find(name, places) or sys.exit(f'no model {name} yet')
        model = found[0]
    model = Path(model).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        mesh = str(model)
        if model.suffix.lower() == '.mdl':       # as a mesh first
            json.dump({'content': str(model.parent), 'world_output': 'x', 'render_output': str(tmp), 'studiomdl': '',
                       'models': [{'name': art, 'source': model.name, 'compile': False}]}, open(tmp / 'models.json', 'w'))
            subprocess.run([sys.executable, str(HERE / 'tools/inventory/extract_models.py'), str(tmp / 'models.json'), '--no-compile'], check=True)
            mesh = art
        item = {'name': art, 'mesh': mesh, 'metal': metal, 'icon_roll': roll}
        if rot:
            item['rot'] = rot
        json.dump({'meshes': str(tmp), 'output': str(tmp / 'out'), 'frames_dir': str(tmp / 'frames'), 'items': [item]}, open(tmp / 'render.json', 'w'))
        r = subprocess.run([BLENDER, '-b', '--python-exit-code', '1', '-P', str(HERE / 'tools/inventory/render_items.py'), '--', str(tmp / 'render.json')], capture_output=True, text=True)
        if r.returncode or not (tmp / 'out' / f'{art}_spin.png').exists():
            sys.exit(r.stdout[-1500:] + r.stderr[-1500:])
        # next to every copy of the model or of the old pictures, or with the things that belong to all maps
        homes = [p for p in places if (p / f'gfx/inventory/{art}_spin.png').exists()]
        homes = [p for p in homes if p != CONTENT / 'HungerRedux'] or [EXTRA]
        for home in homes:
            (home / 'gfx/inventory').mkdir(parents=True, exist_ok=True)
            for end in ('', '_spin'):
                (home / f'gfx/inventory/{art}{end}.png').write_bytes((tmp / 'out' / f'{art}{end}.png').read_bytes())
            print('  pictures in', home / 'gfx/inventory')
    if i['kind'] == 'WEAPON':
        hud_icon(i)


def hud_icon(i):
    """the white outline in the weapon list, and its entry in hud.json. Pictures that were made by hand stay"""
    import numpy as np
    from PIL import Image
    file = find('sprites/hud.json', folders())[0]
    data = json.load(open(file, encoding='utf-8'))
    if i['key'] in data['weapons']:
        return
    picture = Image.open(find(f"gfx/inventory/{i['art']}.png", folders())[0]).convert('RGBA')
    big = picture.crop(picture.getbbox())
    k = min(500 / big.width, 230 / big.height)
    a = np.asarray(big.resize((max(1, round(big.width * k)), max(1, round(big.height * k))), Image.LANCZOS))[..., 3] > 110
    out = np.zeros((256, 512, 4), np.uint8)
    y, x = (256 - a.shape[0]) // 2, (512 - a.shape[1]) // 2
    out[..., :3] = 255
    out[y:y + a.shape[0], x:x + a.shape[1], 3] = a * 255
    path = f"sprites/HUD/weapons/{i['art']}.png"
    (EXTRA / path).parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(out).save(EXTRA / path)
    data['weapons'][i['key']] = {'icon': {'path': path, 'logical_width': 178, 'logical_height': 89, 'preserve_color': True}}
    target = EXTRA / 'sprites/hud.json'
    json.dump(data, open(target, 'w', encoding='utf-8', newline='\n'), indent=2, ensure_ascii=False)
    print('  outline for the weapon list in', EXTRA / path)


# ---------------------------------------------------------------------------------------------------- new ones
def add_row(key, kind, name, about, ammo=None):
    if any(i['key'] in (key, f'weapon_{key}') or i['id'] == f'INV_{key.upper()}' for i in table()):
        sys.exit(f'{key} is in the table already')
    q = lambda s: s.replace('\\', '\\\\').replace('"', '\\"')
    row = f'\t{{ INV_{key.upper()}, INV_CAT_{"WEAPON" if kind == "WEAPON" else "ITEM"}, INV_KIND_{kind}, "{"weapon_" if kind == "WEAPON" else ""}{key}", -1,\n' \
          f'\t\t"{q(name)}", "{q(about)}", "{key}", {"true" if kind == "WEAPON" else "false"}' + (f', "{ammo}"' if ammo else '') + ' },\n'
    s, _ = read(TABLE)
    end = s.index('\n};\n', s.index('g_InventoryItems[] ='))
    edit(TABLE, ('\tINV_COUNT\n', f'\tINV_{key.upper()},\n\tINV_COUNT\n'), (s[end - 60:end + 4], s[end - 60:end + 1] + row + '};\n'))


def new_item(a):
    add_row(a.key, 'KEY', a.name, a.about)
    s, _ = read(DLLS / 'inventory.cpp')
    last = re.findall(r'LINK_ENTITY_TO_CLASS\( item_\w+, CItemInventory \)\n', s)[-1]
    edit(DLLS / 'inventory.cpp', (last, last + f'LINK_ENTITY_TO_CLASS( item_{a.key}, CItemInventory )\n'))
    if a.model:
        target = EXTRA / f'models/items/{a.key}{Path(a.model).suffix.lower()}'
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(Path(a.model).read_bytes())
        print('  model', target)
        if target.suffix == '.glb':
            icon(a.key)
    print(f'In a map: a "item_{a.key}". A slot that wants it: func_itemslot with "item" "{a.key}" (docs/adding-items.md)')


def free_number():
    s = read(DLLS / 'weapons.h')[0]
    ids = dict(re.findall(r'#define (WEAPON_\w+)\s+(\w+)', s))
    taken = set()
    for i in table():
        if i['kind'] == 'WEAPON':
            for p in DLLS.glob('*.cpp'):
                if f"LINK_ENTITY_TO_CLASS( {i['key']}," in read(p)[0]:
                    n = weapon_id(i['key'], p)
                    while n in ids:
                        n = ids[n]
                    taken.add(int(n))
    old = {v: k for k, v in reversed(list(ids.items()))}
    for n in range(1, 31):
        if n not in taken:
            return old.get(str(n), str(n))
    sys.exit('all 30 numbers for weapons are taken (weapons.h)')


def new_weapon(a):
    like = f'weapon_{a.like}'
    source = read(DLLS / 'weapon_arsenal.cpp')[0]
    row = re.search(r'(?:\t//[^\n]*\n)*\t\{ "%s".*?(?=\n\n|\n\};)' % like, source, re.S)
    thrown = next((i for i in table() if i['key'] == like and i['ammo']), None)
    if not row and not thrown:
        sys.exit(f'--like: a gun or an axe of weapon_arsenal.cpp, or something thrown (tnt, molotov), not "{a.like}"')
    K = a.key.upper()
    number = free_number()
    slots = {(int(s), int(p)) for s, p in re.findall(r'\{ "weapon_\w+", WEAPON_\w+, (\d+), (\d+),', source)}
    for p in DLLS.glob('*.cpp'):
        s = read(p)[0]
        slots |= {(int(x), int(y)) for x, y in re.findall(r'iSlot = (\d+);\s*p->iPosition = (\d+);', s)}
    view, world = weapon_models(like)
    models = {}
    for kind, old in (('view', view), ('world', world)):
        mine = f'models/weapons/{kind}/{kind[0]}_{a.key}.mdl'
        models[kind] = mine if find(mine, folders()) else old
        if models[kind] == old:
            print(f'  no {mine} yet: it looks like the {a.like} until there is one')
    add_row(a.key, 'WEAPON', a.name, a.about, K if thrown else None)
    edit(DLLS / 'weapons.h', ('#define WEAPON_MOLOTOV			WEAPON_TRIPMINE\n', f'#define WEAPON_MOLOTOV			WEAPON_TRIPMINE\n#define WEAPON_{K}			{number}\n'))
    if thrown:
        slot = next((3, n) for n in range(10) if (3, n) not in slots)
        s = open(HERE / 'tools/templates/thrown_weapon.cpp', encoding='utf-8').read()
        for x, y in (('@KEY@', a.key), ('@UPPER@', K), ('@CLASS@', ''.join(w.title() for w in a.key.split('_'))), ('@NAME@', a.name), ('@VIEW@', models['view']),
                     ('@WORLD@', models['world']), ('@POSITION@', str(slot[1])), ('@LIKE@', a.like)):
            s = s.replace(x, y)
        write(DLLS / f'{a.key}.cpp', s, False)
        print(f'  written sdk/dlls/{a.key}.cpp')
        edit(DLLS / 'CMakeLists.txt', ('\tmolotov.cpp\n', f'\tmolotov.cpp\n\t{a.key}.cpp\n'))
    else:
        r = row[0]
        r = re.sub(r'\A(\t//[^\n]*\n)*', f'\t// {a.name}\n', r)
        at = int(re.search(r'WEAPON_\w+, (\d+),', r)[1])
        place = next(n for n in range(10) if (at, n) not in slots)
        r = re.sub(r'"%s", WEAPON_\w+, \d+, \d+,' % like, f'"weapon_{a.key}", WEAPON_{K}, {at}, {place},', r)
        r = r.replace(view, models['view']).replace(world, models['world'])
        r = r if r.endswith(',') else r + ','
        edit(DLLS / 'weapon_arsenal.cpp', (row[0], row[0] + '\n\n' + r),
             ('LINK_ENTITY_TO_CLASS( weapon_k43, CArsenalWeapon )\n', f'LINK_ENTITY_TO_CLASS( weapon_k43, CArsenalWeapon )\nLINK_ENTITY_TO_CLASS( weapon_{a.key}, CArsenalWeapon )\n'))
        if 'ARSENAL_MELEE' not in r:
            edit(HERE / 'sdk/cl_dll/view.cpp', ('"winchester", "k43" };', f'"winchester", "k43", "{Path(models["view"]).stem[2:] if models["view"] != view else a.key}" }};'),
                 ('g_PoseAimFov[] = { 70, 70, 70, 65, 70, 55 };', 'g_PoseAimFov[] = { 70, 70, 70, 65, 70, 55, %s };' % (re.search(r'(\d+)[^,]*\},?$', r)[1])))
    icon(a.key)
    print(f'Build the game code, then: give weapon_{a.key}. What makes it special is still yours to write (docs/adding-items.md)')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='what', required=True)
    for what in ('item', 'weapon'):
        q = sub.add_parser(what)
        q.add_argument('key'); q.add_argument('--name', required=True); q.add_argument('--about', required=True)
        q.add_argument('--model') if what == 'item' else q.add_argument('--like', required=True)
    q = sub.add_parser('icon'); q.add_argument('key'); q.add_argument('--rot'); q.add_argument('--roll', type=float, default=-30); q.add_argument('--metal', type=float, default=.3)
    q = sub.add_parser('check'); q.add_argument('game', nargs='?')
    a = p.parse_args()
    if a.what in ('item', 'weapon') and not re.fullmatch(r'[a-z][a-z0-9_]{1,23}', a.key):
        sys.exit('the key: small letters, digits and _, at most 24')
    if a.what == 'check':
        sys.exit(1 if check(a.game) else 0)
    if a.what == 'icon':
        icon(a.key, [float(x) for x in a.rot.split(',')] if a.rot else None, a.roll, a.metal)
    else:
        (new_item if a.what == 'item' else new_weapon)(a)
        check()


if __name__ == '__main__':
    main()
