#!/usr/bin/env python3
"""Static data for the account collections (Forever's Collections window).

Two things come out of a realm's own data:

  * the list of every mount, companion and toy that exists on the realm, each
    with a name, an icon, a model, a source line and, where Forever has the same
    mount or pet, Forever's own Mount / BattlePetSpecies id. The client ships
    this (Lua + JSON); the server sends none of it.
  * the seed of two world tables the server reads: collection_toys and
    collection_sets / collection_set_items.

Usage (see README.md beside this file for the whole recipe):

  build_collections_data.py queries --dbc DBC --dump DUMP
      reads DUMP/learn_items.tsv, writes DUMP/q_*.sql (run them against the
      realm's world database, tab-separated, into DUMP/<name>.tsv)
  build_collections_data.py build --dbc DBC --dump DUMP --out OUT --sql SQL [--realm NAME]
      writes OUT/collections_data.lua, OUT/collections_data.json and the two
      SQL seeds into SQL

Nothing here talks to a database or a server: it reads DBC files and TSV dumps.
"""

import argparse
import collections
import csv
import datetime
import json
import os
import struct
import sys

# Forever's tables are read with the Eternity tooling (centurion/eternity/tools/fdb.py).
# It lives in the main checkout while that work is uncommitted; --fdb-tools points at it.
DEFAULT_FDB_TOOLS = r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools'

# The toys of the realm: Forever's classic toys that exist here as items with a
# use effect. Forever lists an eighth, item 5263; on this data that id is
# "Pocket Lint" with no spell, so it is not a toy.
TOYS = [1973, 13379, 17712, 17716, 18660, 21540, 22728]

LEVEL_CAP = 60
RIDING_CAP = 150
SKILL_MOUNTS = 777
SKILL_COMPANIONS = 778

# Enum.BattlePetSources, which Forever's mount, pet and toy source filters share.
SRC_DROP, SRC_QUEST, SRC_VENDOR, SRC_PROFESSION, SRC_WORLD_EVENT = 0, 1, 2, 3, 6

NO_LOOK_INVTYPES = {0, 2, 11, 12, 18, 24, 27, 28}   # AccountCollectionRules.h IsAppearanceInventoryType

# Inventory types that fill the same slot (a robe is a chest piece, ...).
SLOT_OF_INVTYPE = {20: 5, 14: 13, 21: 13, 22: 13, 23: 13, 17: 13, 25: 15, 26: 15}


class Dbc:
    def __init__(self, folder, name):
        data = open(os.path.join(folder, name + '.dbc'), 'rb').read()
        assert data[:4] == b'WDBC', name
        count, self.fields, size, _ = struct.unpack_from('<4I', data, 4)
        self.rows = [struct.unpack_from('<%dI' % (size // 4), data, 20 + i * size) for i in range(count)]
        self.strings = data[20 + count * size:]
        self.raw = data
        self.size = size
        self.by_id = {row[0]: row for row in self.rows}

    def text(self, offset):
        end = self.strings.index(b'\0', offset)
        return self.strings[offset:end].decode('utf8', 'replace')

    def floats(self, row_index, first, count):
        return struct.unpack_from('<%df' % count, self.raw, 20 + row_index * self.size + first * 4)


def read_tsv(path):
    if not os.path.exists(path):
        return []
    with open(path, encoding='utf8', newline='') as handle:
        return list(csv.DictReader(handle, delimiter='\t', quoting=csv.QUOTE_NONE))


def signed(value):
    value = int(value)
    return value - (1 << 32) if value >= (1 << 31) else value


# Spell.dbc 3.3.5 columns
SP_LEVEL, SP_EFFECT, SP_AURA, SP_ITEMTYPE, SP_MISC, SP_ICON, SP_NAME = 39, 71, 95, 107, 110, 133, 136
EFFECT_CREATE_ITEM, EFFECT_SUMMON, EFFECT_APPLY_AURA = 24, 28, 6
EFFECT_SUMMON_CRITTER = 97      # the classic companions still summon with the old effect
AURA_MOUNTED, AURA_FLY_SPEED, AURA_FLY_SPEED_MOUNTED = 78, 207, 208


class Data:
    def __init__(self, dbc_dir, dump_dir):
        self.dump = dump_dir
        self.spell = Dbc(dbc_dir, 'Spell')
        self.sla = Dbc(dbc_dir, 'SkillLineAbility')
        self.icons = {row[0]: Dbc.text(icon_dbc, row[1]) for icon_dbc in [Dbc(dbc_dir, 'SpellIcon')] for row in icon_dbc.rows}
        self.mount_spells = sorted({row[2] for row in self.sla.rows if row[1] == SKILL_MOUNTS and row[2] in self.spell.by_id})
        self.pet_spells = sorted({row[2] for row in self.sla.rows if row[1] == SKILL_COMPANIONS and row[2] in self.spell.by_id})
        self.masks = collections.defaultdict(list)     # spell -> [(racemask, classmask)]
        for row in self.sla.rows:
            if row[1] in (SKILL_MOUNTS, SKILL_COMPANIONS):
                self.masks[row[2]].append((row[3], row[4]))

        # Two kinds of item hand out a mount or a companion: one teaches the
        # spell (trigger 6), the older kind casts it when used (trigger 0, a
        # miscellaneous item). The server treats the first use of the older
        # kind as learning it, so both count as teachers here.
        self.items = {int(row['entry']): row for row in read_tsv(os.path.join(dump_dir, 'learn_items.tsv'))}
        self.teachers = collections.defaultdict(list)  # spell -> [item rows]
        collectible = set(self.mount_spells) | set(self.pet_spells)
        for item in self.items.values():
            for index in range(1, 6):
                spell_id, trigger = int(item['spellid_%d' % index]), item['spelltrigger_%d' % index]
                if spell_id > 0 and (trigger == '6' or (trigger == '0' and item['class'] == '15' and spell_id in collectible)):
                    self.teachers[spell_id].append(item)

    def spell_name(self, spell_id):
        return self.spell.text(self.spell.by_id[spell_id][SP_NAME])

    def spell_icon(self, spell_id):
        return self.icons.get(self.spell.by_id[spell_id][SP_ICON], '')

    def effects(self, spell_id):
        row = self.spell.by_id[spell_id]
        return [(row[SP_EFFECT + i], row[SP_AURA + i], signed(row[SP_MISC + i]), row[SP_ITEMTYPE + i]) for i in range(3)]

    def collectible_item_ids(self):
        ids = set(TOYS)
        for spell_id in self.mount_spells + self.pet_spells:
            ids.update(int(item['entry']) for item in self.teachers.get(spell_id, []))
        return sorted(ids)

    def summoned_creature(self, spell_id, mount):
        for effect, aura, misc, _ in self.effects(spell_id):
            if mount and effect == EFFECT_APPLY_AURA and aura == AURA_MOUNTED and misc > 0:
                return misc
            if not mount and effect in (EFFECT_SUMMON, EFFECT_SUMMON_CRITTER) and misc > 0:
                return misc
        return 0

    def flies(self, spell_id):
        return any(effect == EFFECT_APPLY_AURA and aura in (AURA_FLY_SPEED, AURA_FLY_SPEED_MOUNTED)
                   for effect, aura, _, _ in self.effects(spell_id))


# ------------------------------------------------------------------ queries

LEARN_ITEMS_QUERY = (
    "SELECT entry, class, subclass, name, displayid, Quality, Flags, FlagsExtra, BuyPrice, SellPrice, InventoryType, AllowableClass, "
    "AllowableRace, ItemLevel, RequiredLevel, RequiredSkill, RequiredSkillRank, requiredspell, RequiredReputationFaction, "
    "RequiredReputationRank, bonding, itemset, spellid_1, spelltrigger_1, spellcharges_1, spellcooldown_1, spellcategory_1, "
    "spellcategorycooldown_1, spellid_2, spelltrigger_2, spellid_3, spelltrigger_3, spellid_4, spelltrigger_4, spellid_5, spelltrigger_5 "
    "FROM item_template WHERE spelltrigger_1=6 OR spelltrigger_2=6 OR spelltrigger_3=6 OR spelltrigger_4=6 OR spelltrigger_5=6 "
    "OR (class=15 AND spellid_1>0) OR entry IN (%s);" % ','.join(str(toy) for toy in TOYS))


def write_queries(data):
    with open(os.path.join(data.dump, 'q_learn_items.sql'), 'w', encoding='utf8', newline='\n') as handle:
        handle.write(LEARN_ITEMS_QUERY + '\n')
    if not data.items:
        print('wrote q_learn_items.sql: run it into learn_items.tsv, then run this mode again for the rest')
        return

    ids = ','.join(str(i) for i in data.collectible_item_ids())
    creatures = sorted(({data.summoned_creature(s, True) for s in data.mount_spells} |
                        {data.summoned_creature(s, False) for s in data.pet_spells}) - {0})
    spawn = "(SELECT CONCAT(c.map,':',ROUND(c.position_x,1),':',ROUND(c.position_y,1)) FROM creature c WHERE c.id=ct.entry LIMIT 1)"
    event = "(SELECT ge.eventEntry FROM creature c JOIN game_event_creature ge ON ge.guid=c.guid WHERE c.id=ct.entry LIMIT 1)"
    spawns = "(SELECT COUNT(*) FROM creature c WHERE c.id=ct.entry)"
    gospawn = "(SELECT CONCAT(g.map,':',ROUND(g.position_x,1),':',ROUND(g.position_y,1)) FROM gameobject g WHERE g.id=gt.entry LIMIT 1)"
    spells = ','.join(str(s) for s in data.mount_spells + data.pet_spells)
    rewards = ['RewardItem%d' % i for i in range(1, 5)] + ['RewardChoiceItemID%d' % i for i in range(1, 7)]
    queries = {
        'vendor': f"SELECT v.item, ct.entry, ct.name, ct.subname, v.ExtendedCost, {spawn} spawn, {event} ev, {spawns} spawns "
                  f"FROM npc_vendor v JOIN creature_template ct ON ct.entry=v.entry WHERE v.item IN ({ids});",
        'cdrop': f"SELECT l.Item, ct.entry, ct.name, ct.`rank`, l.Chance, 0 viaref, {spawn} spawn, {spawns} spawns "
                 f"FROM creature_loot_template l JOIN creature_template ct ON ct.lootid=l.Entry WHERE l.Reference=0 AND l.Item IN ({ids}) "
                 f"UNION ALL SELECT r.Item, ct.entry, ct.name, ct.`rank`, r.Chance, r.Entry, {spawn} spawn, {spawns} spawns "
                 f"FROM reference_loot_template r JOIN creature_loot_template l ON l.Reference=r.Entry "
                 f"JOIN creature_template ct ON ct.lootid=l.Entry WHERE r.Reference=0 AND r.Item IN ({ids});",
        'other': f"SELECT 'go' k, l.Item, gt.entry, gt.name, l.Chance, {gospawn} spawn FROM gameobject_loot_template l "
                 f"JOIN gameobject_template gt ON gt.data1=l.Entry AND gt.type IN (3,25) WHERE l.Reference=0 AND l.Item IN ({ids}) "
                 f"UNION ALL SELECT 'go', r.Item, gt.entry, gt.name, r.Chance, {gospawn} FROM reference_loot_template r "
                 f"JOIN gameobject_loot_template l ON l.Reference=r.Entry JOIN gameobject_template gt ON gt.data1=l.Entry AND gt.type IN (3,25) "
                 f"WHERE r.Reference=0 AND r.Item IN ({ids}) "
                 f"UNION ALL SELECT 'item', l.Item, it.entry, it.name, l.Chance, '' FROM item_loot_template l "
                 f"JOIN item_template it ON it.entry=l.Entry WHERE l.Reference=0 AND l.Item IN ({ids}) "
                 f"UNION ALL SELECT 'item', r.Item, it.entry, it.name, r.Chance, '' FROM reference_loot_template r "
                 f"JOIN item_loot_template l ON l.Reference=r.Entry JOIN item_template it ON it.entry=l.Entry WHERE r.Reference=0 AND r.Item IN ({ids}) "
                 f"UNION ALL SELECT 'fish', l.Item, l.Entry, '', l.Chance, '' FROM fishing_loot_template l WHERE l.Reference=0 AND l.Item IN ({ids}) "
                 f"UNION ALL SELECT 'fish', r.Item, l.Entry, '', r.Chance, '' FROM reference_loot_template r "
                 f"JOIN fishing_loot_template l ON l.Reference=r.Entry WHERE r.Reference=0 AND r.Item IN ({ids});",
        'quest': "SELECT ID, LogTitle, QuestSortID, " + ', '.join(rewards) + " FROM quest_template WHERE " +
                 ' OR '.join(f"{column} IN ({ids})" for column in rewards) + ";",
        'events': "SELECT eventEntry, description FROM game_event;",
        'trainer': "SELECT DISTINCT SpellId FROM trainer_spell WHERE SpellId IN (" + spells + ");",
        'questspell': "SELECT ID, LogTitle, QuestSortID, RewardSpell, RewardDisplaySpell FROM quest_template WHERE RewardSpell IN (" +
                      spells + ") OR RewardDisplaySpell IN (" + spells + ");",
        'creatures': "SELECT entry, name, modelid1, modelid2, modelid3, modelid4 FROM creature_template WHERE entry IN (" +
                     ','.join(str(c) for c in creatures) + ");",
        'set_items': "SELECT entry, class, subclass, name, displayid, Quality, FlagsExtra, InventoryType, AllowableClass, AllowableRace, "
                     "ItemLevel, RequiredLevel, bonding, itemset FROM item_template WHERE itemset > 0;",
    }
    for name, sql in queries.items():
        with open(os.path.join(data.dump, 'q_%s.sql' % name), 'w', encoding='utf8', newline='\n') as handle:
            handle.write(sql + '\n')
    print('wrote', len(queries), 'queries for', len(data.collectible_item_ids()), 'items and', len(creatures), 'creatures')


# -------------------------------------------------------------------- zones

class Zones:
    """Zone names from coordinates: the smallest WorldMapArea rectangle around
    the point. Good for a source line, not for anything that must be exact."""

    def __init__(self, dbc_dir):
        area = Dbc(dbc_dir, 'AreaTable')
        self.area_names = {row[0]: area.text(row[11]) for row in area.rows}
        maps = Dbc(dbc_dir, 'Map')
        self.map_names = {row[0]: maps.text(row[5]) for row in maps.rows}
        self.map_types = {row[0]: row[2] for row in maps.rows}
        wma = Dbc(dbc_dir, 'WorldMapArea')
        self.rects = collections.defaultdict(list)
        for index, row in enumerate(wma.rows):
            if not row[2]:
                continue
            left, right, top, bottom = wma.floats(index, 4, 4)
            self.rects[row[1]].append(((left - right) * (top - bottom), left, right, top, bottom, row[2]))
        for rects in self.rects.values():
            rects.sort()

    def name(self, spawn):
        if not spawn or spawn == 'NULL':
            return ''
        map_id, x, y = spawn.split(':')
        map_id, x, y = int(map_id), float(x), float(y)
        if self.map_types.get(map_id, 0) != 0:
            return self.map_names.get(map_id, '')
        for _, left, right, top, bottom, area in self.rects.get(map_id, []):
            if right <= y <= left and bottom <= x <= top:
                return self.area_names.get(area, '')
        return self.map_names.get(map_id, '')


def money(copper):
    copper = int(copper)
    parts = []
    if copper >= 10000:
        parts.append('%dg' % (copper // 10000))
    if copper % 10000 >= 100:
        parts.append('%ds' % (copper % 10000 // 100))
    if copper % 100 or not parts:
        parts.append('%dc' % (copper % 100))
    return ' '.join(parts)


REPUTATION_RANKS = ['Hated', 'Hostile', 'Unfriendly', 'Neutral', 'Friendly', 'Honored', 'Revered', 'Exalted']


def line(label, text):
    return '|cFFFFD200%s:|r %s' % (label, text)


class Sources:
    def __init__(self, data, dbc_dir):
        self.data = data
        self.zones = Zones(dbc_dir)
        faction = Dbc(dbc_dir, 'Faction')
        self.factions = {row[0]: faction.text(row[23]) for row in faction.rows}
        skill = Dbc(dbc_dir, 'SkillLine')
        self.skills = {row[0]: skill.text(row[3]) for row in skill.rows}
        self.events = {row['eventEntry']: row['description'] for row in read_tsv(os.path.join(data.dump, 'events.tsv'))}

        self.vendors = collections.defaultdict(list)
        for row in read_tsv(os.path.join(data.dump, 'vendor.tsv')):
            self.vendors[int(row['item'])].append(row)
        self.drops = collections.defaultdict(list)
        for row in read_tsv(os.path.join(data.dump, 'cdrop.tsv')):
            self.drops[int(row['Item'])].append(row)
        self.other = collections.defaultdict(list)
        for row in read_tsv(os.path.join(data.dump, 'other.tsv')):
            self.other[int(row['Item'])].append(row)
        self.quests = collections.defaultdict(list)
        for row in read_tsv(os.path.join(data.dump, 'quest.tsv')):
            for column, value in row.items():
                if column.startswith('Reward') and value not in ('0', ''):
                    self.quests[int(value)].append(row)

        self.trained = {int(row['SpellId']) for row in read_tsv(os.path.join(data.dump, 'trainer.tsv'))}
        self.quest_spells = collections.defaultdict(list)
        for row in read_tsv(os.path.join(data.dump, 'questspell.tsv')):
            for column in ('RewardSpell', 'RewardDisplaySpell'):
                if row[column] not in ('0', ''):
                    self.quest_spells[int(row[column])].append(row)

        # profession: a spell of a profession's skill line that creates the item
        skill_of_spell = {}
        for row in data.sla.rows:
            skill_of_spell.setdefault(row[2], row[1])
        self.crafted = {}
        wanted = set(data.collectible_item_ids())
        for row in data.spell.rows:
            for i in range(3):
                if row[SP_EFFECT + i] == EFFECT_CREATE_ITEM and row[SP_ITEMTYPE + i] in wanted and row[0] in skill_of_spell:
                    self.crafted.setdefault(row[SP_ITEMTYPE + i], skill_of_spell[row[0]])

    def of_item(self, item_id):
        """(priority, sourceType, text) candidates of one item, best first."""
        item = self.data.items.get(item_id)
        found = []

        for row in self.vendors.get(item_id, []):
            if int(row['spawns']) == 0:
                continue
            lines = [line('Vendor', row['name'])]
            zone = self.zones.name(row['spawn'])
            if zone:
                lines.append(line('Zone', zone))
            if item and int(item['RequiredReputationFaction']):
                lines.append(line('Faction', '%s - %s' % (self.factions.get(int(item['RequiredReputationFaction']), '?'),
                                                         REPUTATION_RANKS[min(7, int(item['RequiredReputationRank']))])))
            if item and row['ExtendedCost'] == '0' and int(item['BuyPrice']):
                lines.append(line('Cost', money(item['BuyPrice'])))
            if row['ev'] not in ('NULL', '', '0'):
                lines.insert(0, line('World Event', self.events.get(row['ev'].lstrip('-'), 'Holiday')))
                found.append((6, SRC_WORLD_EVENT, '|n'.join(lines)))
            else:
                found.append((1, SRC_VENDOR, '|n'.join(lines)))

        for row in self.quests.get(item_id, []):
            lines = [line('Quest', row['LogTitle'])]
            sort = int(row['QuestSortID'])
            if sort > 0 and self.zones.area_names.get(sort):
                lines.append(line('Zone', self.zones.area_names[sort]))
            found.append((2, SRC_QUEST, '|n'.join(lines)))

        droppers = {}
        for row in self.drops.get(item_id, []):
            if int(row['spawns']) > 0 or int(row['rank']) in (1, 3):
                droppers.setdefault(row['entry'], row)
        if 0 < len(droppers) <= 3:
            best = max(droppers.values(), key=lambda r: float(r['Chance']))
            lines = [line('Drop', best['name'])]
            zone = self.zones.name(best['spawn'])
            if zone:
                lines.append(line('Zone', zone))
            found.append((3, SRC_DROP, '|n'.join(lines)))
        elif droppers:
            found.append((8, SRC_DROP, line('Drop', 'World Drop')))

        for row in self.other.get(item_id, []):
            if row['k'] == 'go':
                lines = [line('Drop', row['name'])]
                zone = self.zones.name(row['spawn'])
                if zone:
                    lines.append(line('Zone', zone))
                found.append((4, SRC_DROP, '|n'.join(lines)))
            elif row['k'] == 'item':
                found.append((5, SRC_DROP, line('Contained in', row['name'])))
            elif row['k'] == 'fish':
                zone = self.zones.area_names.get(int(row['entry']), '')
                found.append((7, SRC_PROFESSION, '|n'.join([line('Profession', 'Fishing')] + ([line('Zone', zone)] if zone else []))))

        if item_id in self.crafted:
            found.append((4, SRC_PROFESSION, line('Profession', self.skills.get(self.crafted[item_id], 'Crafted'))))

        return sorted(found)

    def quest_line(self, row):
        lines = [line('Quest', row['LogTitle'])]
        sort = int(row['QuestSortID'])
        if sort > 0 and self.zones.area_names.get(sort):
            lines.append(line('Zone', self.zones.area_names[sort]))
        return '|n'.join(lines)

    def best(self, item_ids, spell_id=0):
        found = [candidate for item_id in item_ids for candidate in self.of_item(item_id)]
        # a spell no item hands out: a class mount from a quest or a trainer
        for row in self.quest_spells.get(spell_id, []):
            found.append((2, SRC_QUEST, self.quest_line(row)))
        if spell_id in self.trained:
            found.append((3, SRC_VENDOR, line('Trainer', 'Class trainer')))
        found.sort()
        return found[0] if found else None


# -------------------------------------------------------------------- build

def forever_tables(tools):
    sys.path.insert(0, tools)
    import fdb

    def rows(table):
        loaded = fdb.load(table)
        return list(loaded.values()) if isinstance(loaded, dict) else list(loaded)

    mounts = {row['SourceSpellID']: row for row in rows('Mount')}
    displays = {}
    for row in rows('MountXDisplay'):
        displays.setdefault(row['MountID'], row['CreatureDisplayInfoID'])
    pets = {row['SummonSpellID']: row for row in rows('BattlePetSpecies')}
    toys = {row['ItemID']: row for row in rows('Toy')}
    return mounts, displays, pets, toys


def teach_item_facts(items):
    """(the item to show, and what the mildest of the teaching items asks: level, riding)."""
    if not items:
        return None, 0, 0
    mildest = min(items, key=lambda item: (int(item['RequiredLevel']), int(item['RequiredSkillRank']), int(item['entry'])))
    first = min(items, key=lambda item: int(item['entry']))     # the stock item, not a later copy of it
    return first, int(mildest['RequiredLevel']), int(mildest['RequiredSkillRank']) if mildest['RequiredSkill'] == '762' else 0


def faction_of(masks, items):
    """0 Horde, 1 Alliance, None for both (the mount journal's convention)."""
    horde_races, alliance_races = 0x2B2 | 0x200, 0x4D | 0x400
    flags = {int(item['FlagsExtra']) & 3 for item in items}
    if flags == {1}:
        return 0
    if flags == {2}:
        return 1
    races = [race for race, _ in masks if race]
    if races and len(races) == len(masks):
        combined = 0
        for race in races:
            combined |= race
        if combined & horde_races and not combined & alliance_races:
            return 0
        if combined & alliance_races and not combined & horde_races:
            return 1
    return None


def build(data, args):
    sources = Sources(data, args.dbc)
    creatures = {int(row['entry']): row for row in read_tsv(os.path.join(data.dump, 'creatures.tsv'))}
    f_mounts, f_displays, f_pets, f_toys = forever_tables(args.fdb_tools)
    item_display = Dbc(args.dbc, 'ItemDisplayInfo')

    def display_of(creature_id):
        row = creatures.get(creature_id)
        if not row:
            return 0
        return next((int(row['modelid%d' % i]) for i in range(1, 5) if int(row['modelid%d' % i])), 0)

    def entry_common(spell_id, mount):
        items = data.teachers.get(spell_id, [])
        primary, level, riding = teach_item_facts(items)
        source = sources.best([int(item['entry']) for item in items], spell_id)
        beyond = level > LEVEL_CAP or riding > RIDING_CAP
        creature = data.summoned_creature(spell_id, mount)
        entry = collections.OrderedDict()
        entry['spellID'] = spell_id
        entry['name'] = data.spell_name(spell_id)
        entry['icon'] = data.spell_icon(spell_id)
        entry['creatureID'] = creature
        entry['displayID'] = display_of(creature)
        entry['itemID'] = int(primary['entry']) if primary else 0
        entry['sourceType'] = source[1] if source and not beyond else -1
        entry['source'] = source[2] if source and not beyond else ''
        # nothing on the realm hands it out (or only above the level cap):
        # listed once an account has it, never as something to go and get
        entry['hidden'] = not source or beyond
        return entry, items, level, riding

    mounts = []
    for spell_id in data.mount_spells:
        entry, items, level, riding = entry_common(spell_id, True)
        forever = f_mounts.get(spell_id)
        entry['mountID'] = forever['ID'] if forever else 500000 + spell_id
        entry['foreverID'] = forever['ID'] if forever else 0
        entry['mountTypeID'] = forever['MountTypeID'] if forever else 0
        entry['uiModelSceneID'] = forever['UiModelSceneID'] if forever else 0
        if forever and not entry['displayID']:
            entry['displayID'] = f_displays.get(forever['ID'], 0)
        entry['flying'] = data.flies(spell_id)
        entry['faction'] = faction_of(data.masks[spell_id], items)
        entry['requiredLevel'] = level
        entry['requiredRiding'] = riding
        mounts.append(entry)

    companions = []
    for spell_id in data.pet_spells:
        entry, items, level, riding = entry_common(spell_id, False)
        forever = f_pets.get(spell_id)
        entry['speciesID'] = forever['ID'] if forever else 500000 + spell_id
        entry['foreverID'] = forever['ID'] if forever else 0
        entry['petType'] = forever['PetTypeEnum'] if forever else 0
        creature = creatures.get(entry['creatureID'])
        if creature:
            entry['name'] = creature['name']
        primary = min(items, key=lambda item: int(item['entry'])) if items else None
        entry['tradable'] = bool(primary) and primary['bonding'] in ('0', '2', '3')
        companions.append(entry)

    toys = []
    for item_id in TOYS:
        item = data.items.get(item_id)
        if not item or int(item['spellid_1']) <= 0 or item['spelltrigger_1'] != '0':
            print('WARNING: toy', item_id, 'is not an item with a use effect on this realm - left out')
            continue
        source = sources.best([item_id])
        display = item_display.by_id.get(int(item['displayid']))
        entry = collections.OrderedDict()
        entry['itemID'] = item_id
        entry['name'] = item['name']
        entry['icon'] = 'Interface\\Icons\\' + item_display.text(display[5]) if display else ''
        entry['quality'] = int(item['Quality'])
        entry['spellID'] = int(item['spellid_1'])
        entry['cooldownMs'] = max(0, int(item['spellcooldown_1']), int(item['spellcategorycooldown_1']))
        entry['sourceType'] = source[1] if source else -1
        entry['source'] = source[2] if source else ''
        entry['hidden'] = not source
        entry['foreverID'] = f_toys[item_id]['ID'] if item_id in f_toys else 0
        toys.append(entry)

    sets, set_rows, set_item_rows = build_sets(data, args)

    result = collections.OrderedDict()
    result['version'] = 1
    result['realm'] = args.realm
    result['generated'] = datetime.date.today().isoformat()
    result['mounts'] = sorted(mounts, key=lambda e: (e['name'], e['spellID']))
    result['companions'] = sorted(companions, key=lambda e: (e['name'], e['spellID']))
    result['toys'] = sorted(toys, key=lambda e: (e['name'], e['itemID']))

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, 'collections_data.json'), 'w', encoding='utf8', newline='\n') as handle:
        json.dump(result, handle, indent=1, ensure_ascii=False)
        handle.write('\n')
    with open(os.path.join(args.out, 'collections_data.lua'), 'w', encoding='utf8', newline='\n') as handle:
        handle.write('-- Generated by tc-lplus centurion/collections/build_collections_data.py for the realm %s. Do not edit.\n' % args.realm)
        handle.write('-- Every mount, companion and toy that exists on the realm; field list in README.md beside this file.\n')
        handle.write('CollectionsStaticData = ' + to_lua(result) + '\n')

    os.makedirs(args.sql, exist_ok=True)
    write_sql(args, toys, set_rows, set_item_rows)

    def count(entries, key):
        return sum(1 for e in entries if e[key])
    print('mounts %d (%d in Forever, %d with a source, %d hidden)' % (len(mounts), count(mounts, 'foreverID'), len(mounts) - count(mounts, 'hidden'), count(mounts, 'hidden')))
    print('companions %d (%d in Forever, %d with a source, %d hidden)' % (len(companions), count(companions, 'foreverID'), len(companions) - count(companions, 'hidden'), count(companions, 'hidden')))
    print('toys %d, sets %d with %d items' % (len(toys), len(set_rows), len(set_item_rows)))
    by_type = collections.Counter(e['sourceType'] for e in mounts + companions)
    print('source types (mounts + companions):', dict(by_type))


def to_lua(value, indent=0):
    pad = '\t' * indent
    if isinstance(value, dict):
        rows = ['%s\t%s = %s,' % (pad, key, to_lua(item, indent + 1)) for key, item in value.items() if item is not None]
        return '{\n' + '\n'.join(rows) + '\n' + pad + '}'
    if isinstance(value, list):
        if value and isinstance(value[0], dict):
            flat = []
            for item in value:
                fields = ', '.join('%s = %s' % (key, to_lua(field)) for key, field in item.items() if field is not None)
                flat.append('%s\t{ %s },' % (pad, fields))
            return '{\n' + '\n'.join(flat) + '\n' + pad + '}'
        return '{ ' + ', '.join(to_lua(item) for item in value) + ' }'
    if isinstance(value, bool):
        return 'true' if value else 'false'
    if isinstance(value, (int, float)):
        return str(value)
    return '"' + str(value).replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


# --------------------------------------------------------------------- sets

SET_FLAG_PVP, SET_FLAG_HORDE, SET_FLAG_ALLIANCE = 1, 2, 4

SET_LABELS = [
    (range(181, 190), 'Dungeon Set 1'), (range(511, 520), 'Dungeon Set 2'),
    (range(201, 210), 'Tier 1'), (range(210, 219), 'Tier 2'),
    (range(474, 483), "Zul'Gurub"), (range(493, 510), 'Tier 2.5'),
    (range(521, 531), 'Tier 3'),
]

PVP_PREFIXES = [
    ("Champion's", 'Rank 7-10', SET_FLAG_HORDE), ("Lieutenant Commander's", 'Rank 7-10', SET_FLAG_ALLIANCE),
    ("Warlord's", 'Rank 12-13', SET_FLAG_HORDE), ("Field Marshal's", 'Rank 12-13', SET_FLAG_ALLIANCE),
    ("The Defiler's", 'Arathi Basin', SET_FLAG_HORDE), ("The Highlander's", 'Arathi Basin', SET_FLAG_ALLIANCE),
]


def build_sets(data, args):
    item_set = Dbc(args.dbc, 'ItemSet')
    by_set = collections.defaultdict(list)
    for row in read_tsv(os.path.join(data.dump, 'set_items.tsv')):
        by_set[int(row['itemset'])].append(row)

    set_rows, set_item_rows, summary = [], [], []
    for set_id in sorted(by_set):
        # 900 and up are Centurion's own sets and tournament copies
        if set_id >= 900 or set_id not in item_set.by_id:
            continue
        items = by_set[set_id]
        looks = [item for item in items if int(item['InventoryType']) not in NO_LOOK_INVTYPES
                 and int(item['displayid']) and item['class'] in ('2', '4')]
        if len(looks) < 3 or max(int(item['RequiredLevel']) for item in items) > LEVEL_CAP:
            continue

        dbc_row = item_set.by_id[set_id]
        name = item_set.text(dbc_row[1])
        dbc_order = {dbc_row[18 + i]: i for i in range(17) if dbc_row[18 + i]}
        looks.sort(key=lambda item: (dbc_order.get(int(item['entry']), 99), int(item['entry'])))

        class_mask = 0
        for item in looks:
            allowed = signed(item['AllowableClass'])
            if allowed == -1 or (allowed & 0x5FF) == 0x5FF:
                class_mask = 0
                break
            class_mask |= allowed & 0x5FF

        flags, label = 0, 'Classic'
        for ids, text in SET_LABELS:
            if set_id in ids:
                label = text
        for prefix, text, side in PVP_PREFIXES:
            if name.startswith(prefix):
                flags, label = SET_FLAG_PVP | side, text
        extra = {int(item['FlagsExtra']) & 3 for item in looks}
        if extra == {1}:
            flags |= SET_FLAG_HORDE
        elif extra == {2}:
            flags |= SET_FLAG_ALLIANCE

        item_level = max(int(item['ItemLevel']) for item in looks)
        required = max(int(item['RequiredLevel']) for item in looks)
        order = item_level * 10 + (5 if flags & SET_FLAG_PVP else 0)
        if label == 'Classic' and required:
            label = 'Level %d' % required
        set_rows.append((set_id, name, label, class_mask, flags, order))

        seen_slots = set()
        for sort, item in enumerate(looks):
            slot = SLOT_OF_INVTYPE.get(int(item['InventoryType']), int(item['InventoryType']))
            alternate = 1 if slot in seen_slots else 0
            seen_slots.add(slot)
            set_item_rows.append((set_id, int(item['entry']), alternate, sort))

    return summary, set_rows, set_item_rows


def sql_text(text):
    return "'" + text.replace('\\', '\\\\').replace("'", "''") + "'"


def write_sql(args, toys, set_rows, set_item_rows):
    stamp = '-- Generated by centurion/collections/build_collections_data.py (%s). World database of the realm.\n' % datetime.date.today().isoformat()
    with open(os.path.join(args.sql, '02_world_collection_toys.sql'), 'w', encoding='utf8', newline='\n') as handle:
        handle.write(stamp)
        handle.write('-- The toy box: using one of these items puts it into the account\'s toy box instead of casting its spell.\n')
        handle.write('CREATE TABLE IF NOT EXISTS `collection_toys` (\n'
                     '  `item` int unsigned NOT NULL,\n'
                     '  `comment` varchar(100) NOT NULL DEFAULT \'\',\n'
                     '  PRIMARY KEY (`item`)\n'
                     ') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT=\'Account collections: items that are toys\';\n\n')
        handle.write('DELETE FROM `collection_toys` WHERE `item` IN (%s);\n' % ','.join(str(toy['itemID']) for toy in toys))
        handle.write('INSERT INTO `collection_toys` (`item`, `comment`) VALUES\n')
        handle.write(',\n'.join('(%d, %s)' % (toy['itemID'], sql_text(toy['name'])) for toy in toys) + ';\n')

    with open(os.path.join(args.sql, '03_world_collection_sets.sql'), 'w', encoding='utf8', newline='\n') as handle:
        handle.write(stamp)
        handle.write('-- The Sets view of the wardrobe: the realm\'s own item sets. flags: 1 PvP, 2 Horde only, 4 Alliance only.\n')
        handle.write('CREATE TABLE IF NOT EXISTS `collection_sets` (\n'
                     '  `id` int unsigned NOT NULL COMMENT \'ItemSet.dbc id\',\n'
                     '  `name` varchar(100) NOT NULL,\n'
                     '  `label` varchar(60) NOT NULL DEFAULT \'\',\n'
                     '  `class_mask` int unsigned NOT NULL DEFAULT 0,\n'
                     '  `flags` int unsigned NOT NULL DEFAULT 0,\n'
                     '  `ui_order` int unsigned NOT NULL DEFAULT 0,\n'
                     '  PRIMARY KEY (`id`)\n'
                     ') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT=\'Account collections: wardrobe sets\';\n\n')
        handle.write('CREATE TABLE IF NOT EXISTS `collection_set_items` (\n'
                     '  `set_id` int unsigned NOT NULL,\n'
                     '  `item` int unsigned NOT NULL,\n'
                     '  `alternate` tinyint unsigned NOT NULL DEFAULT 0 COMMENT \'1 = fills a slot another item of the set already shows\',\n'
                     '  `sort` tinyint unsigned NOT NULL DEFAULT 0,\n'
                     '  PRIMARY KEY (`set_id`, `item`)\n'
                     ') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT=\'Account collections: items of the wardrobe sets\';\n\n')
        handle.write('DELETE FROM `collection_set_items`;\nDELETE FROM `collection_sets`;\n')
        handle.write('INSERT INTO `collection_sets` (`id`, `name`, `label`, `class_mask`, `flags`, `ui_order`) VALUES\n')
        handle.write(',\n'.join('(%d, %s, %s, %d, %d, %d)' % (row[0], sql_text(row[1]), sql_text(row[2]), row[3], row[4], row[5]) for row in set_rows) + ';\n')
        handle.write('INSERT INTO `collection_set_items` (`set_id`, `item`, `alternate`, `sort`) VALUES\n')
        handle.write(',\n'.join('(%d, %d, %d, %d)' % row for row in set_item_rows) + ';\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('mode', choices=['queries', 'build'])
    parser.add_argument('--dbc', required=True, help="the realm server's DBC folder (a copy)")
    parser.add_argument('--dump', required=True, help='folder of the TSV dumps')
    parser.add_argument('--out', help='where the client data goes')
    parser.add_argument('--sql', help='where the SQL seeds go')
    parser.add_argument('--realm', default='Eternity')
    parser.add_argument('--fdb-tools', default=DEFAULT_FDB_TOOLS)
    args = parser.parse_args()

    data = Data(args.dbc, args.dump)
    if args.mode == 'queries':
        write_queries(data)
    else:
        if not args.out or not args.sql:
            parser.error('build needs --out and --sql')
        build(data, args)


if __name__ == '__main__':
    main()
