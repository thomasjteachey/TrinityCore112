"""The Wildforge Ember, the item that rerolls one modifier of a piece of rolled gear: item 305900 and its spell 94700.

    python make_ember.py out/ [Item.dbc | Spell.dbc ...]

Writes out/ember.sql for the realm's world database, and for every Item.dbc and Spell.dbc given (the server's, the client's)
out/<same name> with the row added, or put in place of the one it has. Everything else in the file stays as it is. What the
spell does is spell_wildforge_ember in src/server/scripts/Custom/custom_rolled_gear.cpp; how often the item drops is
Centurion.RolledGear.Ember.
"""
import struct
import sys
from pathlib import Path

ITEM, SPELL, DISPLAY, ICON = 305900, 94700, 38618, 2327        # both looks are INV_Elemental_Primal_Fire
DONOR = 2828                                                   # Sharpen Blade: used on an item, with the motions of a whetstone
NAME = "Wildforge Ember"
TEXT = "Burns one random modifier out of a Wildforged item and forges a new random one in its place."
CLASS, SUBCLASS = 7, 11                                        # trade goods, other: the auction house and the bots know what to do with it


def signed(value):
    return value & 0xFFFFFFFF


def write(path, out, fields, size, change):
    data = path.read_bytes()
    magic, count, has, width, strings = struct.unpack_from("<4s4I", data)
    assert (magic, has, width) == (b"WDBC", fields, size), path
    rows = [data[20 + i * size:20 + (i + 1) * size] for i in range(count)]
    text = bytearray(data[20 + count * size:])
    assert len(text) == strings, path
    row = change(rows, text)
    key = row[:4]
    at = next((i for i, r in enumerate(rows) if r[:4] == key), None)
    if at is None:
        rows.append(row)
    else:
        rows[at] = row
    (out / path.name).write_bytes(struct.pack("<4s4I", magic, len(rows), fields, size, len(text)) + b"".join(rows) + text)
    print(f"{path}: {count} rows before, {len(rows)} now")


def item_row(rows, text):
    return struct.pack("<8i", ITEM, CLASS, SUBCLASS, -1, -1, DISPLAY, 0, 0)


def spell_row(rows, text):
    row = list(struct.unpack("<234I", next(r for r in rows if struct.unpack_from("<I", r)[0] == DONOR)))
    assert (row[16], row[71]) == (0x10, 54), "not the donor this was written for"

    def string(value):
        raw = value.encode() + b"\0"
        found = text.find(b"\0" + raw)
        if found >= 0:
            return found + 1
        text.extend(raw)
        return len(text) - len(raw)

    row[0] = SPELL
    row[4] |= 0x10000000                    # not in combat
    row[28] = 5                             # 2 seconds
    row[39] = 0                             # no spell level
    row[68], row[69] = signed(-1), 0        # the server says which items will do
    row[71], row[74], row[80], row[86], row[110] = 3, 0, 0, 1, 0       # a dummy on the caster; what it is aimed at is the item
    row[133] = ICON
    row[136], row[153], row[170], row[187] = string(NAME), 0, string(TEXT), 0
    return struct.pack("<234I", *row)


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    item = dict(entry=ITEM, subclass=SUBCLASS, name=NAME, displayid=DISPLAY, Quality=3, BuyPrice=10000, SellPrice=2500, ItemLevel=1, stackable=20,
                spellid_1=SPELL, spelltrigger_1=0, spellcharges_1=-1, spellcooldown_1=-1, spellcategorycooldown_1=-1, bonding=0, Material=-1)
    item["class"] = CLASS
    values = ", ".join("'" + v + "'" if isinstance(v, str) else str(v) for v in item.values())
    (out / "ember.sql").write_text(
        "-- Made by tools/rolledgear/make_ember.py\n"
        f"DELETE FROM item_template WHERE entry = {ITEM};\n"
        f"INSERT INTO item_template ({', '.join('`' + c + '`' for c in item)}) VALUES ({values});\n"
        f"DELETE FROM spell_script_names WHERE spell_id = {SPELL};\n"
        f"INSERT INTO spell_script_names (spell_id, ScriptName) VALUES ({SPELL}, 'spell_wildforge_ember');\n", encoding="utf-8", newline="\n")
    for path in map(Path, sys.argv[2:]):
        if path.name == "Item.dbc":
            write(path, out, 8, 32, item_row)
        elif path.name == "Spell.dbc":
            write(path, out, 234, 936, spell_row)
        else:
            sys.exit(f"{path}: neither Item.dbc nor Spell.dbc")


main()
