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


def check_talents(builds, spells):
    tabs = Table((REALM / "data/dbc/TalentTab.dbc").read_bytes(), 24).rows
    talents = Table((REALM / "data/dbc/Talent.dbc").read_bytes(), 23).rows
    by_first = {t[4]: t for t in talents.values()}
    positions = {spell: (t[0], i) for t in sorted(talents.values()) for i, spell in enumerate(t[4:9]) if spell}
    for cls, tree, body in re.findall(r"\{\s*CLASS_(\w+),\s*(\d),\s*\{(.*?)\}\s*\}", builds, re.S):
        points, ranks, selected = [0, 0, 0], {}, {}
        capstone = False
        for first, rank in re.findall(r"\{\s*(\d+),\s*(\d+)\s*\}", body):
            first, rank = int(first), int(rank)
            row = by_first[first]
            tab = tabs[row[1]]
            branch = tab[22]
            require(not tab[21] and tab[20] & (1 << (CLASSES[cls]-1)), f"Class {first}")
            require(row[0] not in ranks and 1 <= rank <= 5 and points[branch] >= 5*row[2], f"Tier {first}")
            require(not row[13] or ranks.get(row[13], 0) > row[16], f"Prerequisite {first}")
            for i in range(rank):
                spell = row[4+i]
                require(spell in spells and positions[spell] == (row[0], i), f"Rank {spell}")
            points[branch] += rank
            ranks[row[0]] = selected[first] = rank
            capstone |= branch == int(tree) and row[2] == 6
        require(capstone and sum(points) == 51, f"{cls} {tree} missing capstone or points")
        if (cls, tree) == ("ROGUE", "0"):
            require(points == [31, 8, 12] and selected[14057] == 5 and selected[1224716] == 3, "Mutilate")
        if (cls, tree) == ("SHAMAN", "1"):
            require(selected[16268] == 1 and spells[16268][95] == 10, "Enhancement needs Spirit Weapons")
            require(query("""SELECT spell_id FROM spell_script_names WHERE spell_id=16268
                AND ScriptName='spell_ety_sha_spirit_weapons'"""), "Missing Spirit Weapons script")
        if (cls, tree) == ("WARRIOR", "1"):
            require(selected[20500] == 2, "Fury needs full Improved Berserker Rage")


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
    race_skills = Table((REALM / "data/dbc/SkillRaceClassInfo.dbc").read_bytes(), 8).rows
    abilities = Table((REALM / "data/dbc/SkillLineAbility.dbc").read_bytes(), 14).rows
    for skill, spell in ((172, 197), (160, 199)):
        for (race,) in query("SELECT race FROM playercreateinfo WHERE class=7"):
            require(any(r[1] == skill and r[2] & (1 << (race-1)) and r[3] & 64 for r in race_skills.values()),
                    f"Missing shaman skill {skill} for race {race}")
        require(any(r[1:3] == (skill, spell) and r[4] & 64 and r[9] == 2 for r in abilities.values()),
                f"Missing shaman proficiency {spell}")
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

    def pairs(name):
        body = source.split(f"RewardPair {name}[] =")[1].split("};")[0]
        return [tuple(map(int, pair)) for pair in re.findall(r"\{ (\d+), (\d+) \}", body)]

    honor_pairs = pairs("HonorPairs")
    ranks = pairs("RankPairs")
    rewards_by_id = {e: row for row in honor_pairs + ranks for e in row}
    require(len(rewards_by_id) == 2 * (len(honor_pairs) + len(ranks)), "Duplicate reward")
    require(rewards_by_id[19514] == (19514, 19510), "Protector's Band / Legionnaire's Band")
    require(premier <= rewards_by_id.keys(), "Missing Rank 14 counterpart")
    require({a for a, h in ranks} | {272589} == RANK_EXTRAS, "Missing rank rewards")
    require(INSIGNIAS | {272699} <= shared <= premier | INSIGNIAS | {272699}, "Unexpected shared items")
    builds = (ROOT / "src/server/scripts/Custom/BramBuilds.inc").read_text()
    check_talents(builds, spells)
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
    speeds = dict(query(f"SELECT entry, delay FROM item_template WHERE entry IN ({','.join(map(str, premier))})"))
    for a, h in honor_pairs:
        if a in premier or h in premier:
            require(a in premier and h in premier and speeds[a] == speeds[h] and dbc[a][1:3] == dbc[h][1:3],
                    f"Premier weapon type or speed changed {a}/{h}")
    for vendor, column in ((920216, 1), (921216, 0)):
        offers = query(f"SELECT item,ExtendedCost FROM npc_vendor WHERE entry={vendor}")
        if offers:
            require({tuple(row) for row in offers} == {(r[column], 0) for r in arsenal}, f"Vendor {vendor}")
    require(shared & premier <= {w for w, twin, _ in arsenal if w == twin},
            "Shared weapon has a tournament twin")
    # These mirrored pieces exist in the realm data outside the vendor lists.
    extras = {h for a, h in ranks} | {272699}
    shared.update(extras)
    mirrors = query(f"""SELECT i.entry,i.InventoryType,i.AllowableClass,i.itemset,{hit},i.displayid
        FROM item_template i LEFT JOIN item_tournament_link l ON l.world_entry=i.entry
        WHERE i.entry IN ({','.join(map(str, extras))}) AND l.tournament_entry IS NULL
        AND i.class=4 AND i.RequiredLevel<=60 AND i.RequiredHonorRank=0 AND i.BuyPrice=0
        AND i.AllowableRace=-1 AND (i.FlagsExtra & 3)=0 AND i.RequiredSkill=0 AND i.RequiredSpell=0
        AND i.RequiredReputationFaction=0 AND i.HolidayId=0 AND i.ItemLimitCategory=0 AND i.duration=0""")
    require({row[0] for row in mirrors} == extras, "Missing or restricted mirrored rewards")
    for e, kind, classes, bonus, rating, display in mirrors:
        require(dbc[e][5:7] == (display, kind), f"Mirrored reward {e} display or slot")
        for mode in (920, 921):
            stock[mode, e] = e, kind, classes, bonus, rating
    allowed.update(extras)
    data = (ROOT / "src/server/scripts/Custom/BramLoadouts.inc").read_text()
    kits, choices, alternatives = [
        [list(map(int, re.findall(r"\d+", line))) for line in section.splitlines() if line.startswith("    {")]
        for section in data.split("constexpr ")[1:]]
    expected = set(product(CLASSES.values(), range(3), range(2), range(1, 8), range(2)))
    unique = {row[0] for row in query("SELECT entry FROM item_template WHERE maxcount=1 OR (Flags & 524288)<>0")}
    honor_items = premier | INSIGNIAS | extras | BATTLEGROUNDS | RANK_EXTRAS | {
        22651, 22672, 22673, 22748, 22753, 20057, 20059, 20060, 20175, 20194, 20212,
        271907, 271908, 271917, 271940, 271945, 271948, 271953, 271955,
        272063, 272064, 272072, 272095, 272097, 272099, 272103, 272105}
    for (c, t), (_, _, rewards) in profiles.items():
        a, h = SETS[c if c in SETS else (c, t)][2:]
        for side, bonus in enumerate((a, h)):
            pieces = set(sets[bonus][18:35]) - {0}
            require(len(pieces.intersection(map(int, rewards[side].split(",")))) == 6, "Premier reference set")
            for e in pieces:
                require(stock[920, e][3] == stock[921, e][3] == a, f"Broken Premier set {e}")
        for reward in rewards:
            honor_items.update(map(int, reward.split(",")))

    def verify(c, t, side, mask, kit, start=0):
        role = profiles[c, t][0]
        require((role == "Healing") == ((c, t) in HEALERS), f"Healing enchants {c}/{t}")
        arcanum, neck, wrists, hands, cloak, one, two = presets[role]
        if c == 4 or (c, t) == (11, 1):
            cloak = 25083
        plan = {0: arcanum, 1: neck, 2: 22599, 4: 20025, 6: arcanum, 7: 1328948, 8: wrists,
                9: hands, 14: cloak}
        if c == 3:
            plan[17] = 1307050
        if not start:
            require(len(kit) == 19 and not kit[3] and not kit[18], "Layout")
            require(kit[10] != kit[11] and kit[12] != kit[13], "Duplicate jewelry")
            if mask & 2:
                require(kit[12] == 274445-side, "Faction insignia")
                if (c, t) == (4, 0):
                    require(kit[15:17] == [272596 if side else 272843]*2, "Paired Premier daggers")
        if start != 17:
            main, off = kit[15-start:17-start]
            require((dbc[main][6] == 17) == (off == 0), f"Hands {kit}")
            if (c, t) in ((1, 2), (2, 1)):
                require(dbc[off][6] == 14, "Protection needs a shield")
            if (c, t) == (7, 1):
                require(dbc[main][2] in (1, 5) and not off, "Enhancement needs a two-handed axe or mace")
            if (c, t) == (4, 0):
                require(dbc[main][2] == dbc[off][2] == 15, "Mutilate daggers")
            if (c, t) == (4, 2):
                require(dbc[main][2] == 15, "Hemorrhage main hand")
        for i, e in enumerate(kit, start):
            if not e and (i in (3, 16, 18) or (i == 17 and c in (2, 7, 11))):
                continue
            require(e in allowed and (920, e) in stock and (921, e) in stock, f"Missing stock {e}")
            require(mask != 2 or e in honor_items, f"Check honor source {e}")
            require(mask & 2 or e not in honor_items, f"Honor disabled {e}")
            if c == 3 and i == 17:
                require(dbc[e][2] in (2, 3, 18), "Hunter ranged weapon")
            for mode in (920, 921):
                entry, kind, classes, _, rating = stock[mode, e]
                require((entry == e) == (mode == 921 or e in shared), f"Mode {mode}, item {entry}")
                require(rating == stock[921, e][4], f"Hit mismatch {entry}")
                require(classes & (1 << (c-1)) and kind in KINDS[i] and dbc[entry][6] == kind, f"Slot {i}, item {entry}")
                if i == 15:
                    plan[i] = two if kind == 17 else one
                    require(kit.count(e) == 1 or entry not in unique, f"Unique weapon {entry}")
                if i == 16:
                    plan[i] = {14: 1219581, 23: 1219577}.get(kind, 7220)
                if i in plan:
                    check_enchant(entry, plan[i], dbc, spells, enchants)

    swapped = set()

    def flavored(c, t, flavor, mask, kit, start=0):
        result = kit.copy()
        sets = [list(map(int, ids.split(","))) for ids in profiles[c, t][2]]
        for index, e in enumerate(kit):
            if not e or not mask & 2:
                continue
            slot = index + start
            if slot in (0, 2, 4, 6, 7, 9) and e in (sets[0][slot], sets[1][slot]):
                result[index] = sets[flavor][slot]
                if e != result[index]:
                    swapped.add(result[index])
            elif e in rewards_by_id:
                result[index] = rewards_by_id[e][flavor]
            else:
                require(e not in honor_items or e in (19108, 19324, 19325), f"Unpaired reward {e}")
            other = result[index]
            if e != other:
                require(dbc[e][1:3] == dbc[other][1:3], f"Changed type {e}/{other}")
                for mode in (920, 921):
                    require(stock[mode, other][4] == stock[mode, e][4], f"Hit changed {e}/{other}")
                    if e not in (20057, 20212, 20059, 20194, 20060, 20175):  # AB sets have faction IDs
                        require(stock[mode, other][3] == stock[mode, e][3], f"Set changed {e}/{other}")
        verify(c, t, flavor, mask, result, start)

    for c, t, side, mask, lean, *ids in choices:
        expected.remove((c, t, side, mask, lean))
        require(len(ids) == 6, "Hit targets")
        for index in set(ids):
            for flavor in (0, 1):
                flavored(c, t, flavor, mask, kits[index])
    require(len(swapped) == 180, f"Only {len(swapped)} Rank 13 pieces exercised")
    print("Verified both Rank 13 choices across all 180 pieces, including hit and set bonuses.")
    require(not expected, f"Missing options {expected}")
    for c, t, side, mask, first, off, slot in alternatives:
        for flavor in (0, 1):
            flavored(c, t, flavor, mask, [first, off] if slot == 15 else [first], slot)
    print(f"Passed 27 talent builds, {len(choices)} choices x 6 hit targets and {len(alternatives)} "
          "training alternatives in both factions and modes.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-landers", action="store_true", help="Check prerequisites for eternity_landers.sql")
    check(parser.parse_args().before_landers)
