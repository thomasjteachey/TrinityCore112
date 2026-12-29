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
# Armor, then Profile::Gear, then the shared insignia.
KINDS = ({1}, {3}, {5, 20}, {7}, {8}, {10}, {2}, {6}, {9}, {11}, {11}, {12},
         {16}, {13, 17, 21}, {13, 14, 22, 23}, {15, 25, 26, 28}, {12})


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
    armor = {int(n): (list(map(int, a.split(","))), list(map(int, h.split(","))))
             for n, a, h in re.findall(r"constexpr Armor Set(\d+) = \{ \{ ([\d, ]+) \}, \{ ([\d, ]+) \} \};", source)}
    profiles = {(CLASSES[c], int(t)): (int(n), list(map(int, g.split(","))), role)
                for c, t, role, n, g in re.findall(r'CLASS_(\w+), +(\d), "[^"]+", (\w+), Set(\d+), \{ ([\d, ]+) \}', source)}
    require(profiles.keys() == set(product(CLASSES.values(), range(3))), "Missing talent trees")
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
    weapons = source.split("void ChooseWeapons")[1].split("bool MakeOutfit")[0]
    for e in map(int, re.findall(r"\b(\d{4,6})u?\b", weapons)):
        require(e in allowed and all((mode, e) in stock for mode in (920, 921)), f"Fallback {e}")

    for (c, t), horde, mode in product(profiles, (0, 1), (920, 921)):
        key, gear, role = profiles[c, t]
        require((role == "Healing") == ((c, t) in HEALERS), f"Healing enchants {c}/{t}")
        arcanum, neck, wrists, hands, cloak, one, two = presets[role]
        plan = {0: arcanum, 1: 22599, 2: 20025, 3: arcanum, 4: 1328948, 5: hands,
                6: neck, 8: wrists, 12: cloak}
        if c == 3:
            plan[15] = 1307050
        pair = SETS[c if c in SETS else (c, t)][2:]
        pieces = armor[key][horde]
        require(key == pair[0] and set(pieces) == set(sets[pair[horde]][18:35]) - {0}, f"Set {key}")
        kit = pieces + gear + [274444 if horde else 274445]
        require(len(set(kit)) == len(kit) == 17, f"Duplicate item {kit}")
        total = 0
        for i, e in enumerate(kit):
            if not e and i == 14:
                continue
            require(e in allowed, f"Unavailable {e}")
            entry, kind, mask, bonus, rating = stock[mode, e]
            require((entry == e) == (mode == 921 or i == 16), f"Mode {mode}, item {entry}")
            require(mask & (1 << (c - 1)) and kind in KINDS[i] and dbc[entry][6] == kind, f"Slot {i}, item {entry}")
            require(i >= 6 or bonus == key, f"Broken set {entry}")
            if i == 13:
                plan[i] = two if kind == 17 else one
            if i == 14:
                plan[i] = {14: 1219581, 23: 1219577}.get(kind, one)
            if i in plan:
                check_enchant(entry, plan[i], dbc, spells, enchants)
            total += rating
        # Alternate weapons from ChooseWeapons, including both shaman one-hand roles.
        fallback = {1: (278992, 280207), 3: (278477, 278666, 279273, 278957),
                    4: (278670, 278461), 5: (278551,), 7: ((2243,), (278477,), (278551,))[t],
                    8: (278229,), 9: (278229,), 11: (278551,)}
        for e in fallback.get(c, ()):
            entry, kind = stock[mode, e][:2]
            key = {14: 1219581, 15: 1307050, 17: two, 26: 1307050}.get(kind, one)
            check_enchant(entry, key, dbc, spells, enchants)
        require((stock[mode, kit[13]][1] == 17) == (kit[14] == 0), f"Hands {kit}")
        physical = c in (1, 3, 4) or (c, t) in ((2, 1), (2, 2), (7, 1), (11, 1))
        require((c, t) in HEALERS or total >= (50 if physical else 40), f"Hit {c}/{t}: {total}")
    print("Passed 27 specs x 2 factions x 2 modes, including enchants, stock, bonuses and hit targets.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-landers", action="store_true", help="Check prerequisites for eternity_landers.sql")
    check(parser.parse_args().before_landers)
