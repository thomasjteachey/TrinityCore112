#!/usr/bin/env python3
"""Build the spell alert rows for Mados (CenturionSpellAlertData.lua).

A spell alert row says: while the player has aura <SpellID>, draw <texture> at <place> round the
character and light up the action buttons of the spells in <class mask>. On WoW Forever the
server sends the events; on Centurion the client (Ui/SpellActivationOverlay.cpp) raises them
from these rows.

  build_spell_alert_data.py --centurion <Spell.dbc> <lua file>
      Centurion's own procs (CENTURION below): what the client ships. Take Spell.dbc from the
      live server. The spells a row lights up are read from the aura itself (the spells whose
      cast time or cost it changes), so the glow says what the proc really does.

  build_spell_alert_data.py --forever <forever install> <Spell.dbc> <lua file>
      The rows of Forever's own SpellActivationOverlay table. In 1.60.1.71619 the table is
      empty (no row in the DB2, none in the hotfix cache), so this writes an empty list.

  build_spell_alert_data.py --csv <SpellActivationOverlay.csv> <Spell.dbc> <lua file> [--listfile <csv>]
      The rows of a SpellActivationOverlay table exported as CSV (columns ID,
      IconHighlightSpellClassMask_0..3, SpellID, OverlayFileDataID, ScreenLocationID,
      SoundEntriesID, Color, Scale, TriggerType), kept only where Centurion's Spell.dbc has the
      aura. The texture of a row is named after the file the listfile gives for
      OverlayFileDataID; its art must be drawn into Interface\\Centurion\\ButtonVisuals\\Overlays.

All print what was kept and what was dropped, and write

  CenturionSpellAlertData = { { spellID, texture, location, scale, r, g, b, class set, mask1, mask2, mask3 }, ... }
"""
import argparse
import csv
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

SPELL_ACTIVATION_OVERLAY = 1261603       # DBFilesClient/SpellActivationOverlay.db2
NAME, CLASS_SET, CLASS_MASK = 136, 208, 209   # Spell.dbc 3.3.5 columns
EFFECT, AURA, MISC, EFFECT_MASK = 71, 95, 110, 122
APPLY_AURA, ADD_FLAT_MODIFIER, ADD_PCT_MODIFIER = 6, 107, 108
MOD_CAST_TIME, MOD_COST = 10, 14

LEFT, RIGHT, TOP, LEFT_RIGHT, LEFT_RIGHT_OUTSIDE = 1, 2, 3, 9, 11     # Enum.ScreenLocationType

# Which procs alert. In: an aura that empowers the next cast and that the player cannot count on
# (a chance or a critical strike gave it). Out: what a cast or a kill of one's own always gives
# (Solstice, Empowered Moonkin, Holier Strike, Thunderstrike, Focused Insight, Remorseless, the
# interrupt and dispel set bonuses), and WotLK procs no talent, item or boon on Centurion gives.
# { aura, expected name, texture, location, colour, light up the empowered spells' buttons }
# No glow where the aura empowers nearly everything: it would light the whole bar.
CENTURION = [
    (12536, 'Clearcasting', 'Clearcasting', LEFT_RIGHT, (190, 150, 255), False),          # mage: Arcane Concentration
    (22008, 'Netherwind Focus', 'NetherwindFocus', TOP, (255, 255, 255), False),          # mage: Netherwind Regalia
    (16870, 'Clearcasting', 'Clearcasting', LEFT_RIGHT, (140, 255, 150), False),          # druid: Omen of Clarity
    (69369, "Predator's Swiftness", 'PredatorsSwiftness', TOP, (255, 255, 255), True),    # druid: Predatory Strikes
    (16246, 'Clearcasting', 'Clearcasting', LEFT_RIGHT, (120, 200, 255), False),          # shaman: Elemental Focus
    (89745, 'Blurry', 'Blurry', TOP, (255, 255, 255), True),                              # shaman: Improved Flurry
    (81314, 'Righteous Surge', 'SurgeOfLight', LEFT, (255, 205, 90), True),               # priest: Surge of Light, Smite
    (81315, 'Gracious Surge', 'SurgeOfLight', RIGHT, (215, 235, 255), True),              # priest: Surge of Light, Flash Heal
    (90383, 'Kindled Zeal', 'KindledZeal', TOP, (255, 255, 255), True),                   # priest: Artifacts of Nicaea
    (17941, 'Shadow Trance', 'ShadowTrance', LEFT_RIGHT, (255, 255, 255), True),          # warlock: Nightfall
    (21887, "Warrior's Wrath", 'WarriorsWrath', TOP, (255, 255, 255), False),             # warrior: Battlegear of Wrath
] + [
    # Violet Hold, Boon of Clearcasting: one aura per class (90400 + class id)
    (90400 + class_id, 'Clearcasting', 'Clearcasting', LEFT_RIGHT_OUTSIDE, (255, 225, 150), False)
    for class_id in (1, 2, 3, 4, 5, 7, 8, 9, 11)
]


def read_spells(path):
    """spell id -> (name, class set, [class mask x3], [mask x3 of the spells it empowers]) from a 3.3.5 Spell.dbc."""
    data = open(path, 'rb').read()
    magic, count, fields, size, _ = struct.unpack_from('<4sIIII', data, 0)
    if magic != b'WDBC' or fields != 234:
        sys.exit('%s is not a 3.3.5 Spell.dbc' % path)
    strings = data[20 + count * size:]
    spells = {}
    for index in range(count):
        row = struct.unpack_from('<234I', data, 20 + index * size)
        name = strings[row[NAME]:strings.index(b'\0', row[NAME])].decode('utf-8', 'replace')
        empowers = [0, 0, 0]
        for effect in range(3):
            if (row[EFFECT + effect] == APPLY_AURA and row[AURA + effect] in (ADD_FLAT_MODIFIER, ADD_PCT_MODIFIER)
                    and row[MISC + effect] in (MOD_CAST_TIME, MOD_COST)):
                for word in range(3):
                    empowers[word] |= row[EFFECT_MASK + effect * 3 + word]
        spells[row[0]] = (name, row[CLASS_SET], list(row[CLASS_MASK:CLASS_MASK + 3]), empowers)
    return spells


def forever_rows(install):
    from build_combined_bags_art import Casc
    casc = Casc(install, 'wowf')
    casc.load_root()
    entries = casc.root[SPELL_ACTIVATION_OVERLAY]
    data = casc.by_ckey(next((e[0] for e in entries if e[1] & 2), entries[0][0]))
    if data[:4] != b'WDC5':
        sys.exit('SpellActivationOverlay.db2 is not WDC5')
    # the header's record count sits after the magic, the version and the 128-byte build string
    count = struct.unpack_from('<I', data, 136)[0]
    if count:
        sys.exit('Forever\'s SpellActivationOverlay now has %d rows: its column order was never '
                 'seen (the table was empty), so export it as CSV and use --csv.' % count)
    return []


def csv_rows(path, listfile):
    names = {}
    if listfile:
        wanted = set()
        with open(path, newline='') as handle:
            wanted = {row['OverlayFileDataID'] for row in csv.DictReader(handle)}
        with open(listfile, encoding='utf-8', errors='replace') as handle:
            for line in handle:
                fdid, _, name = line.rstrip('\n').partition(';')
                if fdid in wanted:
                    names[int(fdid)] = os.path.splitext(os.path.basename(name))[0]
    rows = []
    with open(path, newline='') as handle:
        for row in csv.DictReader(handle):
            fdid = int(row['OverlayFileDataID'])
            color = int(row['Color']) & 0xFFFFFF
            rows.append({
                'spell': int(row['SpellID']),
                'texture': (names.get(fdid, 'file%d' % fdid) + '.tga') if fdid else '',
                'location': int(row['ScreenLocationID']),
                'scale': float(row['Scale']),
                'rgb': (color >> 16 & 255, color >> 8 & 255, color & 255),
                'mask': [int(row['IconHighlightSpellClassMask_%d' % i]) & 0xFFFFFFFF for i in range(3)],
                'trigger': int(row['TriggerType']),
            })
    return rows


def centurion_rows(spells):
    rows = []
    for spell, name, texture, location, rgb, glow in CENTURION:
        found = spells.get(spell)
        if not found or found[0] != name:
            sys.exit('%d should be %s but Spell.dbc has %s: check the list' % (spell, name, found and found[0]))
        if glow and not any(found[3]):
            sys.exit('%d %s changes no cast time or cost: nothing to light up' % (spell, name))
        rows.append({'spell': spell, 'texture': texture + '.tga', 'location': location, 'scale': 1.0,
                     'rgb': rgb, 'mask': found[3] if glow else [0, 0, 0]})
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--forever', metavar='INSTALL')
    source.add_argument('--csv', metavar='CSV')
    source.add_argument('--centurion', action='store_true')
    parser.add_argument('--listfile')
    parser.add_argument('spell_dbc')
    parser.add_argument('lua')
    args = parser.parse_args()

    spells = read_spells(args.spell_dbc)
    if args.centurion:
        rows, origin = centurion_rows(spells), "Centurion's own procs (its CENTURION list)"
    elif args.forever:
        rows, origin = forever_rows(args.forever), "WoW Forever's SpellActivationOverlay table"
    else:
        rows, origin = csv_rows(args.csv, args.listfile), os.path.basename(args.csv)

    kept, dropped = [], []
    for row in rows:
        if row.get('trigger', 0) != 0:
            dropped.append((row, 'not an aura trigger'))
        elif row['spell'] not in spells:
            dropped.append((row, 'no such spell on Centurion'))
        else:
            kept.append(row)

    lines = ['-- Generated by tc-lplus clientedits/mados/build_spell_alert_data.py from',
             '-- %s: %d rows, %d kept.' % (origin, len(rows), len(kept)),
             '-- { aura spell, texture, location, scale, r, g, b, class set, class mask 1, 2, 3 }.',
             '-- Do not edit by hand.',
             'CenturionSpellAlertData = {']
    for row in kept:
        name, class_set = spells[row['spell']][:2]
        has_mask = any(row['mask'])
        lines.append('\t{ %d, "%s", %d, %g, %d, %d, %d, %d, %d, %d, %d },   -- %s' % (
            row['spell'], row['texture'], row['location'], row['scale'], *row['rgb'],
            class_set if has_mask else 0, *row['mask'], name))
    lines.append('};')
    open(args.lua, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')

    print('%s: %d rows, %d kept, %d dropped' % (origin, len(rows), len(kept), len(dropped)))
    for row in kept:
        print('  kept    %6d %-28s %s' % (row['spell'], spells[row['spell']][0], row['texture']))
    for row, why in dropped:
        print('  dropped %6d %s' % (row['spell'], why))
    print('wrote', args.lua)


if __name__ == '__main__':
    main()
