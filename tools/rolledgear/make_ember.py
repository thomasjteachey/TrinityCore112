"""The items that change a piece of rolled gear, and their spells: the Wildforge Ember (item 305900, spell 94700), which
creatures and chests drop, the six orbs quests give (305901-305906, 94701-94706), and the twelve of Path of Exile's that suit
this gear (305907-305918, 94707-94718), which creatures and chests drop as rarely as they do there.

    python make_ember.py out/ [Item.dbc | Spell.dbc ...]

Writes out/ember.sql for the realm's world database, and for every Item.dbc and Spell.dbc given (the server's, the client's)
out/<same name> with their rows added, or put in place of those it has. Everything else in the file stays as it is. What the
spells do is spell_wildforge_ember and spell_wildforge_orb in src/server/scripts/Custom/custom_rolled_gear.cpp; how often the
items come is Centurion.RolledGear.Ember and Centurion.RolledGear.Orb.*. The orbs are in the order of RolledGearTable.h's Orb.
For the client's packs use pack_client.py: more than one of them has a Spell.dbc, and only the one read first counts.
"""
import struct
import sys
from pathlib import Path
from typing import NamedTuple

DONOR = 2828                                                   # Sharpen Blade: used on an item, with the motions of a whetstone
WHICH = {"prefix": "Prefixes are crit, haste, damage, speed and the other special bonuses.",
         "suffix": "Suffixes are stats, spell power, healing and spell damage."}
CLASS, SUBCLASS = 7, 11                                        # trade goods, other: the auction house and the bots know what to do with it


class Thing(NamedTuple):
    item: int
    spell: int
    display: int
    icon: int            # the same picture, as SpellIcon.dbc numbers it
    quality: int
    buy: int
    sell: int
    script: str
    name: str
    text: str
    stack: int = 20


THINGS = [
    Thing(305900, 94700, 38618, 2327, 3, 10000, 2500, "spell_wildforge_ember", "Wildforge Ember",
          "Burns one random modifier out of a Wildforged item and forges a new random one in its place."),
    Thing(305901, 94701, 23727, 2506, 3, 10000, 2500, "spell_wildforge_orb", "Orb of Reforging",
          "Forges a Wildforged item anew: all its modifiers are replaced as if it had just been found."),
    Thing(305902, 94702, 2935, 287, 4, 150000, 25000, "spell_wildforge_orb", "Orb of Ascension",
          "Raises a Wildforged item to the next rarity, up to legendary, and gives it new random modifiers."),
    Thing(305903, 94703, 26571, 2259, 3, 10000, 2500, "spell_wildforge_orb", "Orb of Prefixes",
          "Replaces every prefix of a Wildforged item with new random ones. The suffixes stay. " + WHICH["prefix"]),
    Thing(305904, 94704, 39424, 2242, 3, 10000, 2500, "spell_wildforge_orb", "Orb of Suffixes",
          "Replaces every suffix of a Wildforged item with new random ones. The prefixes stay. " + WHICH["suffix"]),
    Thing(305905, 94705, 3109, 1973, 3, 10000, 2500, "spell_wildforge_orb", "Unstable Orb of Prefixes",
          "Adds a random prefix to a Wildforged item, or removes one. It cannot have more than its rarity allows. " + WHICH["prefix"]),
    Thing(305906, 94706, 961, 554, 3, 10000, 2500, "spell_wildforge_orb", "Unstable Orb of Suffixes",
          "Adds a random suffix to a Wildforged item, or removes one. It cannot have more than its rarity allows. " + WHICH["suffix"]),
    Thing(305907, 94707, 58413, 3830, 1, 2000, 500, "spell_wildforge_orb", "Orb of Transmutation",
          "Upgrades a white Wildforged item to a green one with random modifiers."),
    Thing(305908, 94708, 38620, 2383, 1, 2000, 500, "spell_wildforge_orb", "Orb of Augmentation",
          "Adds a new random modifier to a green Wildforged item that has room for one."),
    Thing(305909, 94709, 38622, 2379, 1, 4000, 1000, "spell_wildforge_orb", "Orb of Alteration",
          "Forges a green Wildforged item anew: all its modifiers are replaced by new random ones."),
    Thing(305910, 94710, 24730, 1757, 2, 8000, 2000, "spell_wildforge_orb", "Orb of Alchemy",
          "Upgrades a white Wildforged item to a blue one with random modifiers."),
    Thing(305911, 94711, 12309, 3714, 1, 4000, 1000, "spell_wildforge_orb", "Orb of Chance",
          "Upgrades a white Wildforged item to a random rarity: mostly green, sometimes blue, seldom epic, hardly ever legendary."),
    Thing(305912, 94712, 40687, 2371, 3, 40000, 10000, "spell_wildforge_orb", "Regal Orb",
          "Upgrades a green Wildforged item to a blue one. It keeps its modifiers and gains a new random one."),
    Thing(305913, 94713, 3231, 1595, 2, 16000, 4000, "spell_wildforge_orb", "Chaos Orb",
          "Forges a Wildforged item of blue or better rarity anew: all its modifiers are replaced by new random ones."),
    Thing(305914, 94714, 41697, 3976, 4, 200000, 50000, "spell_wildforge_orb", "Exalted Orb",
          "Adds a new random modifier to a Wildforged item of blue or better rarity that has room for one."),
    Thing(305915, 94715, 16209, 2582, 4, 200000, 50000, "spell_wildforge_orb", "Orb of Annulment",
          "Removes a random modifier from a Wildforged item. The last one cannot be removed."),
    Thing(305916, 94716, 38616, 2381, 2, 10000, 2500, "spell_wildforge_orb", "Orb of Scouring",
          "Removes all modifiers from a Wildforged item and makes it white."),
    Thing(305917, 94717, 16300, 1521, 3, 40000, 10000, "spell_wildforge_orb", "Vaal Orb",
          "Corrupts a Wildforged item with an unpredictable result: it may stay as it is, change one or all of its modifiers, gain one, or rise in rarity, up to epic. Nothing can change it afterwards."),
    Thing(305918, 94718, 46253, 2688, 5, 4000000, 1000000, "spell_wildforge_orb", "Mirror of Kalandra",
          "Creates a mirrored copy of a Wildforged item. Nothing can change the copy.", 10),
]


def signed(value):
    return value & 0xFFFFFFFF


def write(path, out, fields, size, change):
    data = path.read_bytes()
    magic, count, has, width, strings = struct.unpack_from("<4s4I", data)
    assert (magic, has, width) == (b"WDBC", fields, size), path
    rows = [data[20 + i * size:20 + (i + 1) * size] for i in range(count)]
    text = bytearray(data[20 + count * size:])
    assert len(text) == strings, path
    for thing in THINGS:
        row = change(thing, rows, text)
        at = next((i for i, r in enumerate(rows) if r[:4] == row[:4]), None)
        if at is None:
            rows.append(row)
        else:
            rows[at] = row
    (out / path.name).write_bytes(struct.pack("<4s4I", magic, len(rows), fields, size, len(text)) + b"".join(rows) + text)
    print(f"{path}: {count} rows before, {len(rows)} now")


def item_row(thing, rows, text):
    return struct.pack("<8i", thing.item, CLASS, SUBCLASS, -1, -1, thing.display, 0, 0)


def spell_row(thing, rows, text):
    row = list(struct.unpack("<234I", next(r for r in rows if struct.unpack_from("<I", r)[0] == DONOR)))
    assert (row[16], row[71]) == (0x10, 54), "not the donor this was written for"

    def string(value):
        raw = value.encode() + b"\0"
        found = text.find(b"\0" + raw)
        if found >= 0:
            return found + 1
        text.extend(raw)
        return len(text) - len(raw)

    row[0] = thing.spell
    row[4] |= 0x10000000                    # not in combat
    row[28] = 5                             # 2 seconds
    row[39] = 0                             # no spell level
    row[68], row[69] = signed(-1), 0        # the server says which items will do
    row[71], row[74], row[80], row[86], row[110] = 3, 0, 0, 1, 0       # a dummy on the caster; what it is aimed at is the item
    row[133] = thing.icon
    row[136], row[153], row[170], row[187] = string(thing.name), 0, string(thing.text), 0
    return struct.pack("<234I", *row)


def add_rows(path, out):
    if path.name == "Item.dbc":
        write(path, out, 8, 32, item_row)
    elif path.name == "Spell.dbc":
        write(path, out, 234, 936, spell_row)
    else:
        sys.exit(f"{path}: neither Item.dbc nor Spell.dbc")


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    lines = ["-- Made by tools/rolledgear/make_ember.py"]
    for thing in THINGS:
        item = dict(entry=thing.item, subclass=SUBCLASS, name=thing.name, displayid=thing.display, Quality=thing.quality, BuyPrice=thing.buy,
                    SellPrice=thing.sell, ItemLevel=1, stackable=thing.stack, spellid_1=thing.spell, spelltrigger_1=0, spellcharges_1=-1,
                    spellcooldown_1=-1, spellcategorycooldown_1=-1, bonding=0, Material=-1)
        item["class"] = CLASS
        values = ", ".join("'" + v + "'" if isinstance(v, str) else str(v) for v in item.values())
        lines += [f"DELETE FROM item_template WHERE entry = {thing.item};",
                  f"INSERT INTO item_template ({', '.join('`' + c + '`' for c in item)}) VALUES ({values});",
                  f"DELETE FROM spell_script_names WHERE spell_id = {thing.spell};",
                  f"INSERT INTO spell_script_names (spell_id, ScriptName) VALUES ({thing.spell}, '{thing.script}');"]
    (out / "ember.sql").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    for path in map(Path, sys.argv[2:]):
        add_rows(path, out)


if __name__ == "__main__":
    main()
