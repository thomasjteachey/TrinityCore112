"""Check the Gurubashi profiles against Eternity's actual stock and DBCs (read only)."""
import argparse
from itertools import product
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from one_time_pvp_gear import SETS, require
from stage_pvp_sets import REALM, Table, query

ROOT = Path(__file__).resolve().parents[4]
CLASSES = dict(zip("WARRIOR PALADIN HUNTER ROGUE PRIEST SHAMAN MAGE WARLOCK DRUID".split(),
                   (1, 2, 3, 4, 5, 7, 8, 9, 11)))
HEALERS = {(2, 0), (5, 0), (5, 1), (7, 2), (11, 2)}
# EquipmentSlots order. A zero ranged entry leaves that slot alone.
KINDS = ({1}, {2}, {3}, set(), {5, 20}, {6}, {7}, {8}, {9}, {10}, {11}, {11}, {12}, {12},
         {16}, {13, 17, 21}, {13, 14, 22, 23}, {15, 25, 26, 28}, set())

# Non-Premier rewards accepted by the honor option, including training fallbacks.
BATTLEGROUNDS = {
    19095, 19096, 19097, 19098, 19085, 19086, 19108, 19324, 19325,  # Alterac Valley
    19510, 19514, 19518, 19522, 19526, 19530, 19542, 19546,       # Warsong Gulch
    20068, 20071, 20072, 20073,                                   # Arathi Basin
    271913, 272068,                                               # Darkspear Islands
}
# Rank 3 cape and the rank 8 belt/wrists outside the six-piece sets.
RANK_EXTRAS = {
    272589, 272747, 272748, 272754, 272756, 272767, 272769, 272770, 272773, 272778, 272779,
    272790, 272791, 272806, 272809, 272822, 272825, 273327, 273328, 273389, 273390, 273397,
    273398, 273425, 273428, 274185, 274186, 274200, 274201, 274208, 274209,
}
INSIGNIAS = {274444, 274445}
# Raw item rating for the reviewed Wowcalc sheets and realm substitutions.
# These are regression checks, not universal hit caps. Talent hit is separate.
HIT = {(1, 0): (23, 41), (1, 1): (15, 33), (1, 2): (21, 21), (2, 1): (39, 39), (2, 2): (50, 50),
       (3, 0): (15, 40), (3, 1): (15, 40), (3, 2): (15, 40), (4, 0): (13, 33), (4, 1): (0, 20),
       (4, 2): (0, 20), (7, 1): (13, 31), (11, 1): (28, 28)}
SIX_PIECE = {(1, 2), (2, 1), (2, 2), (11, 1)}


def check_scrolls(dbc, spells, enchants, before_landers):
    enchanting = {r[2] for r in Table((REALM / "data/dbc/SkillLineAbility.dbc").read_bytes(), 14).rows.values()
                  if r[1] == 333}
    expected = (set(range(273458, 273636)) - {273603}) | {274426, 289559, 100547}
    ids = ",".join(map(str, sorted(expected)))
    scrolls = dict(query(f"""SELECT entry, spellid_1 FROM item_template WHERE entry IN ({ids})
        AND class=0 AND subclass=6 AND spelltrigger_1=0 AND spellcharges_1=-1
        AND (Flags & 268435456)<>0 AND RequiredSkill=0 AND RequiredSpell=0"""))
    if before_landers:
        require(not query("SELECT entry FROM item_template WHERE entry=100547"), "Strength slot occupied")
        scrolls[100547] = 1248668
    else:
        require(100547 in scrolls, "Landers Strength scroll missing or invalid. Check eternity_landers.sql")
    require(scrolls.keys() == expected and len(set(scrolls.values())) == 180, "Incomplete scrolls")
    require(scrolls[100547] == 1248668, "Strength scroll collision")
    sql = (ROOT / "centurion/eternity/server/eternity_landers_60.sql").read_text()
    stock = set(map(int, re.findall(r"\((\d+)\)", sql.split("START TRANSACTION")[0])))
    require(len(stock) == 86 and stock <= expected, "Level 60 Landers list")
    require({273604, 273620, 273583, 273556, 273573, 273589, 273633} <= stock and
            stock.isdisjoint({273482, 273528, 273597, 273616, 273617}), "Landers Agility ranks")
    weapons = 0
    for entry, key in scrolls.items():
        spell = spells[key]
        require(dbc[entry][1:3] == (0, 6) and key in enchanting and spell[71] == 53, f"Scroll {entry}")
        require(any(enchants[spell[110]][2:5]), f"Empty enchant {entry}")
        cls, mask, inv = spell[68:71]
        if key == 13419:  # Eternity's Minor Agility correction in SpellMgr
            cls = 4
        if entry in stock and (cls == 2 or mask & 64 or inv & ((1 << 14) | (1 << 23))):
            weapons += 1
    require(weapons == 37, "Scroll page split")
    for vendor, price in ((920093, 4), (921093, 3004)):
        offers = query(f"SELECT item,ExtendedCost FROM npc_vendor WHERE entry={vendor} AND item IN ({ids})")
        if before_landers:
            require(not offers and query(f"""SELECT entry FROM creature_template WHERE entry={vendor}
                AND (npcflag & 128)<>0 AND ScriptName='' AND AIName=''"""), f"Landers {vendor} already modified")
            continue
        require(query(f"""SELECT entry FROM creature_template WHERE entry={vendor}
            AND (npcflag & 129)=129 AND ScriptName='npc_ety_landers'"""), f"Landers {vendor} menu missing")
        require({tuple(r) for r in offers} == {(i, price) for i in stock}, f"Landers {vendor} scroll stock")
    if before_landers:
        print("Landers preflight only. Scrolls are not installed.")
    else:
        print(f"Both Landers vendors have {len(stock)} level 60 scrolls each and the required menu script.")


def check_enchant(entry, key, dbc, spells, enchants):
    cls, subclass = dbc[entry][1:3]
    spell = spells[key]
    item_class, mask, inv = spell[68:71]
    require(item_class == cls and (not mask or mask & (1 << subclass)) and
            (not inv or inv & (1 << dbc[entry][6])), f"Wrong enchant target {entry}/{key}")
    enchant = enchants[spell[110]]
    require(spell[71] == 53 and any(enchant[2:5]) and not enchant[35] and enchant[37] <= 60,
            f"Invalid enchant {entry}/{key}")


def check(before_landers=False):
    source = (ROOT / "src/server/scripts/Custom/custom_eternity_outfitter.cpp").read_text()
    sql = (ROOT / "centurion/eternity/server/eternity_forever_vendors.sql").read_text()
    allowed = {int(n) for n in re.findall(r"\((\d+)\)", sql.split("DROP TEMPORARY TABLE IF EXISTS unavailable_gear")[0])}
    require({274444, 274445, 278478, 17068} <= allowed, "Missing current gear")
    require(allowed.isdisjoint({17073, 18814, 19384, 21579, 22416, 12584, 16345}), "Later gear")
    premier = {272452, *range(272591, 272605), *range(272681, 272687), 278469,
               272693, *range(272838, 272852), *range(272856, 272860), 278157, 278158, 278468}
    require(len(premier) == 44 and premier <= allowed, "Incomplete Premier arsenal")
    sets = Table((REALM / "data/dbc/ItemSet.dbc").read_bytes(), 53).rows
    dbc = Table((REALM / "data/dbc/Item.dbc").read_bytes(), 8).rows
    spells = Table((REALM / "data/dbc/Spell.dbc").read_bytes(), 234).rows
    enchants = Table((REALM / "data/dbc/SpellItemEnchantment.dbc").read_bytes(), 38).rows
    check_scrolls(dbc, spells, enchants, before_landers)
    presets = {role: tuple(map(int, keys.split(","))) for role, keys in
               re.findall(r"constexpr Enchants (\w+) += \{ ([\d, ]+) \};", source)}
    pair = r"\{\s*\{ ([\d, ]+) \},\s*\{ ([\d, ]+) \}\s*\}"
    honor = {name: (a, h) for name, a, h in re.findall(r"constexpr FactionOutfits (\w+) = " + pair, source)}
    profiles = {}
    for c, t, role, rewards, a, h in re.findall(
            r'CLASS_(\w+), (\d), "[^"]+", (\w+), (\w+),\s*\{ ([\d, ]+) \},\s*\{ ([\d, ]+) \}', source):
        key = CLASSES[c], int(t)
        require(key not in profiles, f"Duplicate profile {key}")
        profiles[key] = role, (a, h), honor[rewards]
    require(profiles.keys() == set(product(CLASSES.values(), range(3))), "Missing talent trees")
    shared = set(map(int, re.search(r"SharedItems = \{([\d,\s]+)\}", source)[1].split(",")))
    require(INSIGNIAS <= shared <= premier | INSIGNIAS, "Unexpected shared items")
    builds = (ROOT / "src/server/game/Eternity/EternityPvpBuilds.h").read_text()
    choices = [(CLASSES[c], int(t)) for c, t in re.findall(r"\{\s*CLASS_(\w+),\s*(\d),\s*\{", builds)]
    require(sorted(choices) == sorted(profiles), "Each outfit needs exactly one matching PvP build")
    hit = "+".join(f"IF(i.StatsCount>={n} AND i.stat_type{n}=31,i.stat_value{n},0)" for n in range(1, 11))
    rows = query(f"""SELECT DISTINCT v.entry DIV 1000, COALESCE(l.world_entry,v.item), v.item,
        i.InventoryType,i.AllowableClass,i.itemset,{hit} FROM npc_vendor v
        JOIN item_template i ON v.item=i.entry LEFT JOIN item_tournament_link l ON l.tournament_entry=i.entry
        WHERE v.entry BETWEEN 920000 AND 921999 AND i.class IN (2,4) AND i.RequiredLevel<=60
        AND i.AllowableRace=-1 AND (i.FlagsExtra & 3)=0 AND i.RequiredSkill=0 AND i.RequiredSpell=0
        AND i.RequiredReputationFaction=0 AND i.HolidayId=0 AND i.ItemLimitCategory=0 AND i.duration=0""")
    stock = {(mode, world): (entry, kind, mask, bonus, rating)
             for mode, world, entry, kind, mask, bonus, rating in rows}
    arsenal = query(f"""SELECT w.entry, COALESCE(l.tournament_entry,w.entry), w.InventoryType
        FROM item_template w LEFT JOIN item_tournament_link l ON l.world_entry=w.entry
        WHERE w.entry IN ({','.join(map(str, sorted(premier)))})
        AND w.BuyPrice=0 AND w.RequiredLevel<=60 AND w.RequiredHonorRank=0""")
    require(len(arsenal) == 44, "Missing Rank 14 items")
    for world, twin, kind in arsenal:
        require(dbc[world][6] == dbc[twin][6] == kind, f"Premier item {world}/{twin}")
    for vendor, column in ((920216, 1), (921216, 0)):
        offers = query(f"SELECT item,ExtendedCost FROM npc_vendor WHERE entry={vendor}")
        if offers:
            require({tuple(row) for row in offers} == {(r[column], 0) for r in arsenal}, f"Vendor {vendor}")
    require(shared - INSIGNIAS <= {w for w, twin, _ in arsenal if w == twin},
            "Shared weapon has a tournament twin")
    weapons = source.split("void ChooseWeapons")[1].split("// Only the faction")[0]
    fallback_ids = set(map(int, re.findall(r"\b(\d{4,6})u?\b", weapons)))
    require(fallback_ids <= premier | BATTLEGROUNDS, "Non-PvP weapon fallback")
    for e, mode in product(fallback_ids, (920, 921)):
        require(e in allowed and (mode, e) in stock, f"Fallback {e}")
        require((stock[mode, e][0] == e) == (mode == 921 or e in shared), f"Fallback mapping {e}")

    # Include every training fallback, even when the default item is a different weapon type.
    fallback = {
        1: {272593, 272840, 272601, 272848, 272600, 272847, 272591, 272838, 272684, 272859, 19324},
        2: {272601, 272848},
        3: {272603, 272850, 272594, 272841, 272599, 272846, 272595, 272842},
        4: {19542, 19546},
        5: {272681, 272857, 272686, 278157},
        7: {272593, 272840, 272601, 272848, 272603, 272850, 272681, 272857, 278469, 278468},
        8: {272683, 272856, 272603, 272850, 272685, 278158},
        11: {272681, 272857, 272685, 278158},
    }
    fallback[9] = fallback[8]
    require(fallback_ids == set.union(*fallback.values()), "Review changed weapon fallbacks")
    for (c, t), horde, mode, limited in product(profiles, (0, 1), (920, 921), (False, True)):
        role, mixed, rewards = profiles[c, t]
        kit = list(map(int, (rewards if limited else mixed)[horde].split(",")))
        require(len(kit) == 19 and kit[3] == kit[18] == 0, f"Layout {c}/{t}")
        require(len(set(kit) - {0}) == sum(bool(e) for e in kit), f"Duplicate item {kit}")
        require(kit[12] == (274444 if horde else 274445), f"Insignia {c}/{t}")
        require(bool(kit[17]) != (limited and c in (2, 7, 11)), f"Ranged/relic {c}/{t}")
        require((role == "Healing") == ((c, t) in HEALERS), f"Healing enchants {c}/{t}")
        arcanum, neck, wrists, hands, cloak, one, two = presets[role]
        plan = {0: arcanum, 1: neck, 2: 22599, 4: 20025, 6: arcanum, 7: 1328948, 8: wrists,
                9: hands, 14: cloak}
        if c == 3:
            plan[17] = 1307050
        # Wowcalc uses the healing priest set on its mixed Shadow sheet.
        set_key = c if c in SETS else (c, 0 if c == 5 and not limited else t)
        alliance, other = SETS[set_key][2:]
        pieces = set(sets[other if horde else alliance][18:35]) - {0}
        expected = 4
        if limited or (c, t) in SIX_PIECE:
            expected = 6
        elif c in (1, 4):
            expected = 3
        elif (c, t) == (7, 0):
            expected = 5
        require(len(pieces.intersection(kit)) == expected, f"Premier pieces {c}/{t}/{horde}/{limited}")
        total = 0
        for i, e in enumerate(kit):
            if not e and i in (3, 16, 17, 18):
                continue
            require(e in allowed and (mode, e) in stock, f"Unavailable {e} in {mode}")
            entry, kind, mask, bonus, rating = stock[mode, e]
            require((entry == e) == (mode == 921 or e in shared), f"Mode {mode}, item {entry}")
            require(mask & (1 << (c - 1)) and kind in KINDS[i] and dbc[entry][6] == kind, f"Slot {i}, item {entry}")
            if limited:
                require(e in pieces | RANK_EXTRAS | INSIGNIAS | premier | BATTLEGROUNDS, f"Non-PvP item {e}")
            if e in pieces:
                require(bonus == alliance, f"Broken set {entry}")
            if i == 15:
                plan[i] = two if kind == 17 else one
            if i == 16:
                plan[i] = {14: 1219581, 23: 1219577}.get(kind, one)
            if i in plan:
                check_enchant(entry, plan[i], dbc, spells, enchants)
            total += rating
        for e in fallback[c]:
            entry, kind = stock[mode, e][:2]
            spell = {14: 1219581, 15: 1307050, 17: two, 23: 1219577, 26: 1307050}.get(kind, one)
            check_enchant(entry, spell, dbc, spells, enchants)
        require((stock[mode, kit[15]][1] == 17) == (kit[16] == 0), f"Hands {kit}")
        if (c, t) in ((1, 2), (2, 1)):
            require(dbc[kit[16]][6] == 14, "Protection needs a shield")
        if (c, t) == (4, 0):
            require(all(dbc[e][2] == 15 for e in kit[15:17]), "Mutilate needs two daggers")
        if c == 3:
            require(dbc[kit[17]][2] in (2, 3, 18), "Hunter needs a bow, gun or crossbow")
        if not limited:
            require(total == HIT.get((c, t), (0, 0))[horde], f"Hit changed {c}/{t}: {total}")
    print("Passed 27 specs x 2 factions x 2 modes x 2 gear pools, including enchants, stock and PvP sources.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-landers", action="store_true", help="Check prerequisites for eternity_landers.sql")
    check(parser.parse_args().before_landers)
