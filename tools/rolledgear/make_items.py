"""The plain items under rolled gear: item_template rows 300000-305999 and their Item.dbc rows.

    python make_items.py stock.tsv out/ [Item.dbc ...]

stock.tsv comes from stock_items.sql, run on the realm's world database. Writes out/rolled_gear_items.sql, and for every
Item.dbc given (the server's, the client's) out/<same name> with the rows added. An item has no stats of its own: those are
rolled (src/server/game/Miscellaneous/RolledGearTable.h). Its looks, material and speed come from the nearest item of the
game; armor and damage follow what green items have at each item level, a little more for each rarity.
"""
import re
import struct
import sys
from pathlib import Path

FIRST, BANDS, STEP = 300000, 18, 5
RARITY = [(1, 0.90), (2, 1.00), (3, 1.08), (4, 1.17), (5, 1.25)]     # quality, share of a green item's armor and damage
FIELDS = "entry cls sub inv quality level required display armor block durability material sheath sound low high delay sell ammo range name".split()

CLOTH = "Tattered Homespun Linen Seersucker Woolen Flannel Silk Satin Mageweave Brocade Velvet Runecloth Damask Felcloth Mooncloth Dreamweave Starweave Aetherweave".split()
LEATHER = "Ragged Rawhide Cured Tanned Boiled Studded Stitched Hardened Scaled Thick Rugged Barbed Wyvernhide Direhide Devilsaur Corehound Dragonhide Dreadhide".split()
MAIL = "Rusted Loose Ringed Chain Linked Riveted Banded Scale Splinted Laminated Steelscale Mithril Wyrmscale Thorium Drakescale Obsidian Darkscale Elementium".split()
PLATE = [""] * 8 + ["Steel", "Burnished", "Ornate", "Mithril", "Tempered", "Thorium", "Arcanite", "Obsidian", "Dark Iron", "Elementium"]
METAL = ["Crude", "Copper", "Tarnished", "Bronze", "Notched", "Soldier's", "Forged", "Steel", "Gilded", "Truesilver", "Mithril", "Runed", "Thorium", "Etched",
         "Arcanite", "Obsidian", "Dark Iron", "Elementium"]
WOOD = "Gnarled Ashwood Birch Elm Oaken Hickory Yew Carved Ironwood Ebonwood Bloodwood Runewood Blackwood Starwood Arcwood Petrified Ancient Worldtree".split()
JEWEL = ["Copper", "Brass", "Bronze", "Silver", "Amber", "Jade", "Agate", "Gold", "Citrine", "Opal", "Truesilver", "Star Ruby", "Sapphire", "Emerald", "Diamond",
         "Obsidian", "Arcanite", "Onyx"]
WORDS = {(4, 1): CLOTH, (4, 2): LEATHER, (4, 3): MAIL, (4, 4): PLATE, (4, 6): METAL, (4, 0): JEWEL, (2, 10): WOOD, (2, 2): WOOD, (2, 18): WOOD, (2, 19): WOOD}

NOUNS = {   # what a plain one is called; the names in RolledGearTable.h are for orange items
    (4, 1): {1: "Hood", 3: "Mantle", 5: "Vest", 9: "Cuffs", 10: "Gloves", 6: "Sash", 7: "Leggings", 8: "Slippers", 16: "Cloak"},
    (4, 2): {1: "Cowl", 3: "Shoulders", 5: "Tunic", 9: "Bracers", 10: "Grips", 6: "Belt", 7: "Breeches", 8: "Boots"},
    (4, 3): {1: "Coif", 3: "Spaulders", 5: "Hauberk", 9: "Wristguards", 10: "Handguards", 6: "Girdle", 7: "Legguards", 8: "Treads"},
    (4, 4): {1: "Helm", 3: "Pauldrons", 5: "Breastplate", 9: "Vambraces", 10: "Gauntlets", 6: "Waistguard", 7: "Legplates", 8: "Greaves"},
    (4, 0): {2: "Pendant", 11: "Ring", 12: "Charm", 23: "Orb"}, (4, 6): {14: "Shield"},
    (2, 15): {13: "Dagger"}, (2, 13): {13: "Claw"}, (2, 0): {13: "Axe"}, (2, 4): {13: "Mace"}, (2, 7): {13: "Sword"}, (2, 1): {17: "Battleaxe"},
    (2, 5): {17: "Warhammer"}, (2, 6): {17: "Halberd"}, (2, 8): {17: "Greatsword"}, (2, 10): {17: "Staff"}, (2, 2): {15: "Bow"}, (2, 3): {26: "Rifle"},
    (2, 18): {26: "Crossbow"}, (2, 19): {26: "Wand"}}

# medians of the realm's green items at these item levels; past 65 the line goes on
LEVELS = [5, 15, 25, 35, 45, 55, 65]
CHEST = {1: [12, 27, 39, 47, 59, 71, 82], 2: [54, 70, 86, 102, 122, 146, 161], 3: [104, 144, 183, 213, 248, 300, 342], 4: [0, 0, 0, 0, 446, 534, 597]}
OF_CHEST = {5: 1.0, 7: 0.875, 1: 0.8125, 3: 0.75, 8: 0.6875, 10: 0.625, 6: 0.5625, 9: 0.4375, 16: 0.5}
SHIELD, BLOCK = [160, 328, 495, 678, 1408, 1691, 1946], [2, 5.4, 8.6, 13.7, 19.5, 28.6, 36.2]
ONE_HAND, TWO_HAND = [3.6, 7.7, 12.5, 18.6, 26.7, 33.2, 38.0], [5.0, 10.4, 17.2, 23.9, 34.0, 42.5, 49.0]
BOW, WAND = [3.0, 6.0, 10.4, 14.4, 20.5, 25.8, 29.8], [7.0, 12.2, 20.3, 29.7, 38.5, 50.0, 57.5]


def at(line, level):
    i = min(max((level - 5) // 10, 0), len(LEVELS) - 2)
    a, b = line[i], line[i + 1]
    return a + (b - a) * (level - LEVELS[i]) / 10


def kinds():
    """The 52 kinds, read out of the table the game itself uses."""
    text = (Path(__file__).resolve().parents[2] / "src/server/game/Miscellaneous/RolledGearTable.h").read_text(encoding="utf-8")
    text = text[text.index("kinds[KIND_COUNT] ="):text.index("return kinds[")]
    found = [(int(a), int(b), int(c)) for a, b, c in re.findall(r"\{\s*(\d+),\s*(\d+),\s*(\d+),\s*[A-Z_0-9]+,\s*\"", text)]
    if len(found) != 52:
        sys.exit(f"{len(found)} kinds in RolledGearTable.h instead of 52")
    return found


def main():
    stock = []
    for line in Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace").splitlines():
        cells = line.split("\t")
        if len(cells) == len(FIELDS):
            stock.append({f: (c if f == "name" else float(c)) for f, c in zip(FIELDS, cells)})
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)

    items, dbc, names = [], [], set()
    share_price = [0.4, 1.0, 1.4, 2.0, 3.0]
    for kind, (cls, sub, inv) in enumerate(kinds()):
        same = {13: (13, 21, 22)}.get(inv, (inv,))
        looks = [s for s in stock if s["cls"] == cls and s["sub"] == sub and s["inv"] in same and (cls == 4 or s["delay"] > 0)]
        used = {}
        for band in range(BANDS):
            level = (band + 1) * STEP
            if (cls, sub) == (4, 4) and band < 8:       # nobody wears plate before level 40
                continue
            name = f"{WORDS.get((cls, sub), METAL)[band]} {NOUNS[cls, sub][inv]}"
            assert name not in names, name
            names.add(name)
            for rarity, (quality, share) in enumerate(RARITY):
                entry = FIRST + kind * 100 + band * 5 + rarity
                # the nearest look in level and quality, one this kind has not had yet when there is a choice
                like = min(looks, key=lambda s: (abs(s["level"] - level) + 6 * abs(s["quality"] - min(quality, 4)) + 8 * used.get(s["display"], 0), s["entry"]))
                used[like["display"]] = used.get(like["display"], 0) + 1
                row = dict(entry=entry, subclass=sub, name=name, displayid=int(like["display"]), Quality=quality, InventoryType=inv, ItemLevel=level,
                           RequiredLevel=min(60, max(1, level - 5)), bonding=0 if quality == 1 else 2, Material=int(like["material"]), sheath=int(like["sheath"]),
                           SoundOverrideSubclass=int(like["sound"]), armor=0, block=0, delay=0, dmg_min1=0, dmg_max1=0, ammo_type=0, RangedModRange=0)
                row["class"] = cls
                if cls == 4:
                    row["armor"] = round(share * (at(SHIELD, level) if sub == 6 else at(CHEST[sub], level) * OF_CHEST[inv] if sub else 0))
                    row["block"] = round(share * at(BLOCK, level)) if sub == 6 else 0
                else:
                    line = WAND if sub == 19 else BOW if inv in (15, 26) else TWO_HAND if inv == 17 else ONE_HAND
                    row["delay"] = int(like["delay"])
                    hit = at(line, level) * share * like["delay"] / 1000
                    spread = 0.3 if sub == 19 or inv in (15, 26, 13) else 0.2
                    row["dmg_min1"], row["dmg_max1"] = max(1, round(hit * (1 - spread))), max(2, round(hit * (1 + spread)))
                    row["ammo_type"], row["RangedModRange"] = int(like["ammo"]), int(like["range"])
                # about what vendors pay for a green one; the nearest look is no guide, some of those sell for 1 copper or 50 gold
                sell = max(1, round(0.045 * level ** 3 * (2.5 if cls == 2 else 1) * share_price[rarity]))
                row["SellPrice"], row["BuyPrice"] = sell, sell * 5
                items.append(row)
                dbc.append(struct.pack("<8i", entry, cls, sub, row["SoundOverrideSubclass"], row["Material"], row["displayid"], inv, row["sheath"]))

    columns = list(items[0])
    quote = lambda v: "'" + v.replace("'", "''") + "'" if isinstance(v, str) else str(v)
    sql = ["-- Made by tools/rolledgear/make_items.py", f"DELETE FROM item_template WHERE entry BETWEEN {FIRST} AND {FIRST + 5999};"]
    for i in range(0, len(items), 200):
        sql.append(f"INSERT INTO item_template ({', '.join('`' + c + '`' for c in columns)}) VALUES")
        sql.append(",\n".join("(" + ", ".join(quote(r[c]) for c in columns) + ")" for r in items[i:i + 200]) + ";")
    (out / "rolled_gear_items.sql").write_text("\n".join(sql) + "\n", encoding="utf-8", newline="\n")

    for path in map(Path, sys.argv[3:]):
        data = path.read_bytes()
        magic, count, fields, size, strings = struct.unpack_from("<4s4I", data)
        assert (magic, fields, size) == (b"WDBC", 8, 32), path
        rows = [data[20 + i * 32:52 + i * 32] for i in range(count)]
        assert struct.pack("<8i", 25, 2, 7, -1, 1, 1542, 21, 3) in rows, "not the Item.dbc this was written for"
        rows = [r for r in rows if not FIRST <= struct.unpack_from("<I", r)[0] < FIRST + 6000]
        body = b"".join(rows + dbc) + data[20 + count * 32:]
        (out / path.name).write_bytes(struct.pack("<4s4I", magic, len(rows) + len(dbc), fields, size, strings) + body)
        print(f"{path.name}: {count} rows before, {len(rows) + len(dbc)} now")
    print(f"{len(items)} items, {len(set(r['displayid'] for r in items))} looks")
    for r in items[::397]:
        print(" ", r["entry"], r["name"], "q", r["Quality"], "ilvl", r["ItemLevel"], "armor", r["armor"], "block", r["block"], "dmg", r["dmg_min1"], r["dmg_max1"], r["delay"], "sell", r["SellPrice"])


main()
