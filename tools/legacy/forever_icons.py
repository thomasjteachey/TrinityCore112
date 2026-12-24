"""Forever's own icons for the Legacy system, where the 3.3.5 client has no file of that name (owner, 2026-12-24).

  python forever_icons.py art <Forever casc tools dir> <out dir>     Interface\\... tree for the client pack
  python forever_icons.py dbc <dir with Spell, SpellIcon, Achievement .dbc> [...]   point the rows at them, in place

Every other Legacy icon has the same name in both clients, so it needs nothing. The art step reads the
Forever install on this machine; the files are not kept in the repository.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CLASSES = {1: 'warrior', 2: 'paladin', 3: 'hunter', 4: 'rogue', 5: 'priest', 7: 'shaman', 8: 'mage', 9: 'warlock', 11: 'druid'}
# SpellIcon ids are fixed, so the server's and the client's rows stay equal whatever else is in the file.
ICON_IDS = {name: 5280 + i for i, name in enumerate(
    ['classicon_' + c for c in CLASSES.values()] + ['inv_misc_basket_04', 'achievement_guild_ridelikethewind'])}
WINDOW_ICONS = ['ui_chat', 'achievement_guildperk_honorablemention', 'achievement_guildperk_everybodysfriend']
TREES = {'professions': 'TreeProfessions', 'adventure': 'TreeAdventure', 'progression': 'TreeResourcefulness'}
F_SPELL_ICON, F_SPELL_NAME, F_ACH_ICON = 133, 136, 42


def art(tools, out):
    import pickle
    from PIL import Image
    sys.path.insert(0, tools)
    import fcasc, fdb
    casc = fcasc.open_casc()
    with open(os.path.join(fcasc.DATA, 'names.pkl'), 'rb') as f:
        names = pickle.load(f)
    ids = {path.lower(): file for file, path in names.items()}
    read = lambda file: casc.by_ckey(fcasc.pick(casc.root[file]))
    icons = os.path.join(out, 'Interface', 'Icons')
    window = os.path.join(out, 'Interface', 'Centurion', 'Legacy')
    os.makedirs(icons, exist_ok=True)
    os.makedirs(window, exist_ok=True)
    for name in list(ICON_IDS) + WINDOW_ICONS:
        data = read(ids['interface/icons/%s.blp' % name])
        assert data[:4] == b'BLP2', name
        with open(os.path.join(icons, name + '.blp'), 'wb') as f:
            f.write(data)
    members = fdb.load('UiTextureAtlasMember')
    atlases = fdb.load('UiTextureAtlas')
    for row in members.values() if isinstance(members, dict) else members:
        name = str(row.get('CommittedName') or '').lower()
        tree = name.startswith('ui-legacy-tree-') and TREES.get(name.split('-')[3])
        if tree:
            data = read(atlases[row['UiTextureAtlasID']]['FileDataID'])
            assert data[:4] == b'BLP2' and data[8] == 3, 'an uncompressed sheet'
            size = struct.unpack_from('<II', data, 12)
            start = struct.unpack_from('<I', data, 20)[0]
            sheet = Image.frombytes('RGBA', size, data[start:start + 4 * size[0] * size[1]], 'raw', 'BGRA')
            box = [row['Committed' + side] for side in ('Left', 'Top', 'Right', 'Bottom')]
            sheet.crop(box).resize((256, 256), Image.LANCZOS).save(os.path.join(window, tree + '.tga'))


def dbc(folder):
    sys.path.insert(0, os.path.join(HERE, '..', 'blood_beneath_arena'))
    from dbcrow import DBC
    import json
    with open(os.path.join(HERE, 'forever_legacy.json'), encoding='utf8') as f:
        data = json.load(f)
    load = lambda name: DBC(os.path.join(folder, name))
    spell, icon, ach = load('Spell.dbc'), load('SpellIcon.dbc'), load('Achievement.dbc')
    have = {icon.u(r, 0): r for r in icon.recs}
    for name, id_ in ICON_IDS.items():
        path = 'Interface\\Icons\\' + name
        if id_ in have:
            assert icon.s(icon.u(have[id_], 1)) == path, 'SpellIcon %d is taken' % id_
            continue
        row = bytearray(icon.rs)
        struct.pack_into('<II', row, 0, id_, icon.add_string(path))
        icon.recs.append(row)
        icon.n += 1
    perks = {e['name']: e['icon'] for t in data['trees'] for n in t['nodes'] for e in n['entries'][:1] if e['icon'] in ICON_IDS}
    changed = [0, 0]
    for r in spell.recs:
        if 96000 <= spell.u(r, 0) < 96140 and spell.s(spell.u(r, F_SPELL_NAME)) in perks:
            struct.pack_into('<I', r, 4 * F_SPELL_ICON, ICON_IDS[perks[spell.s(spell.u(r, F_SPELL_NAME))]])
            changed[0] += 1
    wanted = {c['id']: ICON_IDS[c['icon']] for c in data['challenges'] if c.get('icon') in ICON_IDS}
    for r in ach.recs:
        if ach.u(r, 0) in wanted:
            struct.pack_into('<I', r, 4 * F_ACH_ICON, wanted[ach.u(r, 0)])
            changed[1] += 1
    for table, name in ((spell, 'Spell.dbc'), (icon, 'SpellIcon.dbc'), (ach, 'Achievement.dbc')):
        table.save(os.path.join(folder, name))
    print('%s: %d spells, %d achievements' % (folder, *changed))


if __name__ == '__main__':
    if sys.argv[1] == 'art':
        art(*sys.argv[2:])
    else:
        for folder in sys.argv[2:]:
            dbc(folder)
