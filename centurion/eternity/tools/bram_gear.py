"""Generate Bram's loadouts from a vendor XML export and the WoWSims Forever item DB."""
import argparse
from collections import Counter, defaultdict
from itertools import combinations
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[3]
CUSTOM = ROOT / 'src/server/scripts/Custom'
CLASSES = dict(zip('WARRIOR PALADIN HUNTER ROGUE PRIEST SHAMAN MAGE WARLOCK DRUID'.split(),
                   (1, 2, 3, 4, 5, 7, 8, 9, 11)))
RAID, HONOR, DUNGEON = 1, 2, 4
PROFICIENCY = {1: {0, 1, 4, 5, 6, 7, 8, 10, 13, 15}, 2: {0, 1, 4, 5, 6, 7, 8},
               3: {1, 6, 8, 10}, 4: {4, 7, 13, 15}, 5: {4, 10, 15}, 7: {0, 1, 4, 5, 10, 13, 15},
               8: {7, 10, 15}, 9: {7, 10, 15}, 11: {4, 5, 10, 13, 15}}
RANGED = {1: {2, 3, 16, 18}, 2: {7}, 3: {2, 3, 18}, 4: {2, 3, 16, 18}, 7: {9}, 11: {8}}
ARMOR = {1: 4, 2: 4, 3: 3, 4: 2, 7: 3, 11: 2}
SLOTS = {1: 0, 2: 1, 3: 2, 5: 4, 20: 4, 6: 5, 7: 6, 8: 7, 9: 8, 10: 9, 11: 10, 12: 12,
         16: 14, 13: 15, 17: 15, 21: 15, 14: 16, 22: 16, 23: 16, 15: 17, 25: 17, 26: 17, 28: 17}


def numbers(text):
    return tuple(map(int, text.split(',')))


def guides(source):
    pair = r"\{\s*\{ ([\d, ]+) \},\s*\{ ([\d, ]+) \}\s*\}"
    honor = {name: (numbers(a), numbers(h)) for name, a, h in
             re.findall(r"constexpr FactionOutfits (\w+) = " + pair, source)}
    for c, t, role, rewards, a, h in re.findall(
            r'CLASS_(\w+), (\d), "[^"]+", (\w+), (\w+),\s*\{ ([\d, ]+) \},\s*\{ ([\d, ]+) \}', source):
        for side, mixed in enumerate((a, h)):
            yield CLASSES[c], int(t), side, role, numbers(mixed), honor[rewards][side]


class Item:
    def __init__(self, row):
        self.id = int(row['entry'])
        self.kind = int(row['InventoryType'])
        self.sub = int(row['subclass'])
        self.slot = SLOTS[self.kind]
        self.level = int(row['ItemLevel'])
        self.classes = int(row['AllowableClass'])
        self.unique = int(row['maxcount']) == 1 or int(row['Flags']) & 0x80000
        self.stats = Counter()
        for n in range(1, int(row['StatsCount']) + 1):
            self.stats[int(row[f'stat_type{n}'])] += int(row[f'stat_value{n}'])
        self.dps = 500 * (float(row['dmg_min1']) + float(row['dmg_max1'])) / max(int(row['delay']), 1)
        self.max_damage = float(row['dmg_max1'])
        self.armor = int(row['armor'])


def catalog(xml, database):
    sql = (ROOT / 'centurion/eternity/server/eternity_forever_vendors.sql').read_text()
    allowed = set(map(int, re.findall(r'\((\d+)\)', sql.split('DROP TEMPORARY TABLE IF EXISTS unavailable_gear')[0])))
    items = {}
    for node in ET.parse(xml).iter('row'):
        r = {field.attrib['name']: field.text for field in node}
        if int(r['entry']) not in allowed or int(r['InventoryType']) not in SLOTS:
            continue
        if int(r['RequiredLevel']) > 60 or int(r['AllowableRace']) != -1 or int(r['FlagsExtra']) & 3:
            continue
        if any(int(r[k]) for k in ('RequiredSkill', 'requiredspell', 'requiredhonorrank', 'RequiredReputationFaction',
                                   'ItemLimitCategory', 'HolidayId', 'duration', 'RandomProperty', 'RandomSuffix')):
            continue
        item = Item(r)
        items[item.id] = item
    drops = {}
    for record in json.loads(database.read_bytes())['items']:
        if record['id'] not in items or record.get('phase') != 1:
            continue
        for src in record.get('sources', []):
            d = src.get('drop', {}).get('difficulty')
            if d in (1, 2):
                drops[record['id']] = RAID if d == 2 else DUNGEON
    return items, drops


def options(items, drops, c, t, side, role, mixed, honor, stamina):
    heal = role == 'Healing'
    physical = role in ('Strength', 'Agility', 'Defense')
    protection = (c, t) in ((1, 2), (2, 1))
    dual = c == 4 or (c, t) == (1, 1)
    two = c == 3 or (c, t) in ((1, 0), (2, 2), (7, 1), (11, 1))
    pieces = {honor[j] for j in (0, 2, 4, 6, 7, 9)}
    # The existing faction tables include the realm's stat-identical rank belt/wrist substitutions.
    pvp = set(honor) - {0}
    pvp.update(range(272591, 272605) if side else range(272838, 272852))
    pvp.update(range(272681, 272687) if side else range(272856, 272860))
    pvp.update((272452, 278469) if side else (272693, 278157, 278158, 278468))
    # Only reviewed faction battleground pieces from the mixed lists.
    pvp.update(set(mixed) & {19085, 19086, 19095, 19096, 19097, 19098, 19108, 19325, 19510, 19514,
                             19518, 19522, 19526, 19530, 20057, 20059, 20060, 20068, 20071, 20072,
                             20073, 20175, 20194, 20212, 271907, 271908, 271913, 271917, 271940,
                             271945, 271948, 271953, 271955, 272063, 272068, 272072, 272095, 272097,
                             272099, 272103, 272105})
    pvp.update((22651, 22673) if side else (22672, 22748, 22753))
    if role != 'Healing':
        pvp.add(19325)
    sources = dict(drops)
    sources.update(dict.fromkeys(pvp, HONOR))
    slots = defaultdict(list)
    rating, scores = {0: 0}, {0: 0}

    for e, source in sorted(sources.items()):
        if e not in items:
            continue
        item = items[e]
        slot, sub, kind = item.slot, item.sub, item.kind
        if not item.classes & (1 << (c - 1)):
            continue
        if slot in (0, 2, 4, 5, 6, 7, 8, 9) and sub > ARMOR.get(c, 1):
            continue
        if slot == 17 and sub not in RANGED.get(c, {19}):
            continue
        if slot in (15, 16):
            if kind == 14 and not (protection or c in (2, 7)) or kind == 23 and physical:
                continue
            if kind in (13, 17, 21, 22) and sub not in PROFICIENCY[c]:
                continue
            if kind == 17 and (dual or protection) or two and kind != 17:
                continue
            if (c, t) == (7, 1) and sub not in (1, 5):
                continue
            if c == 4 and t == 0 and sub != 15:
                continue
        st = item.stats
        if physical:
            power = st[3] * (2.6 if c in (3, 4, 11) else 1.2) + st[4] * (0.25 if c == 3 else 1.8)
            power += st[38] + (st[39] if c == 3 else 0) + 1.5*st[32] + st[37] + st[36]
            if protection:
                power += sum(st[j] for j in (12, 13, 14, 15)) + item.armor * .018
            if slot == 15 and c not in (3, 11) or slot == 17 and c == 3:
                power += item.dps * 3 + item.max_damage * .45
        else:
            power = 1.55*st[45] + 1.15*st[5] + 1.3*st[32] + st[36]
            power += (.9 if heal else .2)*st[6] + (2.4 if heal else .6)*st[43]
            if kind == 14:
                power += item.armor * .012
        # Reject wrong-role stat sticks even if they would fill the last few points of hit.
        if e not in mixed and e not in pvp and slot < 15 and slot != 12:
            if physical and st[45] and not (st[3] or st[4] or st[38]):
                continue
            if not physical and not (st[45] or st[5] or st[43]):
                continue
        # A low score is insufficient here. Training fallbacks must also be physical.
        if physical and (slot == 15 or kind == 22) and st[45] and not (st[3] or st[4] or st[38]):
            continue
        if physical and kind == 14 and st[45]:
            continue
        if not physical and slot == 15 and not (st[45] or st[5] or st[43]):
            continue
        # Realms include proc-only items. Guide picks give those a baseline value.
        bonus = (22 if slot in (12, 17) else 10) if e in mixed else 0
        if e in honor:
            bonus += 4
        if c == 4 and t in (0, 2) and e == (272596 if side else 272843):
            bonus += 22
        if c == 4 and t == 1 and sub == 7 and slot == 15:
            bonus += 15
        if kind == 28 and e == {2: (23201, 22400, 22401), 7: (22395, 22395, 23200),
                                11: (22398, 22397, 22398)}[c][t]:
            bonus += 18
        scores[e] = power + (3.0 if stamina else 1.25)*st[7] + bonus + .1*item.level
        rating[e] = st[31]
        slots[slot].append(e)
        if kind == 13 and dual:
            slots[16].append(e)
    return slots, scores, rating, pieces, sources


def combinations_for(items, c, t, mask, slots, sources, honor):
    pool = {slot: [i for i in ids if sources[i] & mask] for slot, ids in slots.items()}
    for slot in (0, 1, 2, 4, 5, 6, 7, 8, 9, 14, 17):
        candidates = pool.get(slot, [])
        if not candidates and slot == 17 and c in (2, 7, 11):
            candidates = [0]
        yield slot, [(i,) for i in candidates]
    yield 10, list(combinations(pool[10], 2))
    if mask & HONOR:
        yield 12, [(honor[12], e) for e in pool[12] if e != honor[12]]
    else:
        yield 12, list(combinations(pool[12], 2))
    hands = []
    for main in pool[15]:
        if c == 4 and t == 2 and items[main].sub != 15:
            continue
        if items[main].kind == 17:
            hands.append((main, 0))
            continue
        for off in pool.get(16, []):
            if main == off and items[main].unique:
                continue
            kind = items[off].kind
            if (c, t) in ((1, 2), (2, 1)) and kind != 14:
                continue
            if c == 4 and kind not in (13, 22):
                continue

            if c != 4 and (c, t) != (1, 1) and kind in (13, 22):
                continue
            hands.append((main, off))
    yield 15, hands


def solve(items, profile, mask, data):
    c, t, side, role, _, honor = profile
    slots, scores, rating, pieces, sources = data
    # Preserve the best partial outfit for each hit rating and Premier piece count.
    states = {(0, 0): (0, (0,)*19)}
    fallbacks = {}
    for slot, choices in combinations_for(items, c, t, mask, slots, sources, honor):
        if not choices:
            raise ValueError((c, t, side, mask, slot))
        best = {}
        for pair in choices:
            hit = sum(rating[e] for e in pair)
            count = sum(e in pieces for e in pair)
            score = sum(scores[e] for e in pair)
            if slot == 15 and (c, t) == (1, 1) and items[pair[1]].kind == 14:
                score -= 1000  # Untrained fallback only.
            if slot == 15 and pair[1] and items[pair[1]].kind in (13, 22):
                score -= items[pair[1]].max_damage * .35
            if slot == 15 and c == 4 and t in (0, 2) and pair == (honor[15],)*2:
                score += 25
            best[hit, count] = max(best.get((hit, count), (-1e9, ())), (score, pair))
            if slot in (15, 17) and pair[0] and mask in (1, 2, 4):
                skills = tuple(sorted({items[e].sub for e in pair if e and items[e].kind not in (14, 23)}))
                key = slot, skills, bool(slot == 15 and pair[1] and items[pair[1]].kind == 14)
                fallbacks[key] = max(fallbacks.get(key, (-1e9, ())), (score, pair))
        next_states = {}
        for (hit, count), (score, outfit) in states.items():
            for (add, num), (value, pair) in best.items():
                key = hit + add, count + num
                if key not in next_states or next_states[key][0] < score + value:
                    next_states[key] = score + value, outfit[:slot] + pair + outfit[slot+len(pair):]
        states = next_states

    def winner(target):
        def merit(state):
            (hit, pieces), (power, _) = state
            bonus = 30*(pieces >= 2) + 28*(pieces >= 3) + 36*(pieces >= 6)
            # Hit is valuable up to cap. Limit the price of the last point.
            cost = 0 if role == 'Healing' else 18*max(target-hit, 0) + 5*max(hit-target, 0)
            return power + bonus - cost, -abs(target-hit)
        return max(states.items(), key=merit)[1][1]
    return [winner(i) for i in range(0, 51, 10)], fallbacks


def generate(xml, database):
    items, drops = catalog(xml, database)
    kits, table, training = {}, [], []
    source = (CUSTOM / 'custom_eternity_outfitter.cpp').read_text()
    for profile in guides(source):
        c, t, side = profile[:3]
        for stamina in (0, 1):
            data = options(items, drops, *profile, stamina)
            for mask in range(1, 8):
                outfits, fallbacks = solve(items, profile, mask, data)
                ids = [kits.setdefault(kit, len(kits)) for kit in outfits]
                table.append((c, t, side, mask, stamina, *ids))
                if not stamina:
                    for score, pair in sorted(fallbacks.values(), reverse=True):
                        training.append((score, (c, t, side, mask, pair[0], pair[1] if len(pair) > 1 else 0,
                                                 17 if len(pair) == 1 else 15)))
    # Runtime takes the first trained match across all enabled sources.
    training = [row for _, row in sorted(training, key=lambda entry: (entry[1][:3], -entry[0]))]
    assert len(table) == 27*2*2*7 and len(kits) < 65536
    out = ['// Generated by centurion/eternity/tools/bram_gear.py. World item IDs.']
    for name, rows in [('Outfit Kits', kits), ('Selection Selections', table), ('Alternative Alternatives', training)]:
        out.extend(['constexpr ' + name + '[] =', '{'])
        for row in rows:
            if name == 'Selection Selections':
                out.append('    { ' + ', '.join(map(str, row[:5])) + ', { ' + ', '.join(map(str, row[5:])) + ' } },')
            else:
                out.append('    { ' + ', '.join(map(str, row)) + ' },')
        out.append('};')
    (CUSTOM / 'BramLoadouts.inc').write_text('\n'.join(out)+'\n')
    print(len(kits), 'distinct outfits,', len(table), 'choices,', len(training), 'training alternatives')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('xml', type=Path)
    parser.add_argument('database', type=Path)
    args = parser.parse_args()
    generate(args.xml, args.database)
