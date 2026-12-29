"""Check the Gurubashi profiles against Eternity's actual stock and DBCs (read only)."""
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


def check():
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
    armor = {int(n): (list(map(int, a.split(","))), list(map(int, h.split(","))))
             for n, a, h in re.findall(r"constexpr Armor Set(\d+) = \{ \{ ([\d, ]+) \}, \{ ([\d, ]+) \} \};", source)}
    profiles = {(CLASSES[c], int(t)): (int(n), list(map(int, g.split(","))))
                for c, t, n, g in re.findall(r'CLASS_(\w+), +(\d), "[^"]+", Set(\d+), \{ ([\d, ]+) \}', source)}
    require(profiles.keys() == set(product(CLASSES.values(), range(3))), "Missing talent trees")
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
        key, gear = profiles[c, t]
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
            total += rating
        require((stock[mode, kit[13]][1] == 17) == (kit[14] == 0), f"Hands {kit}")
        physical = c in (1, 3, 4) or (c, t) in ((2, 1), (2, 2), (7, 1), (11, 1))
        require((c, t) in HEALERS or total >= (50 if physical else 40), f"Hit {c}/{t}: {total}")
    print("Passed 27 specs x 2 factions x 2 modes, including stock, DBC slots, bonuses and hit targets.")


if __name__ == "__main__":
    check()
