#!/usr/bin/env python3
"""The King's Menagerie: eight cloth items (305920-305927), their set (1080) and its spells (94720-94727).

    make_set.py <out> [Item.dbc | ItemSet.dbc | Spell.dbc ...]

Writes <out>/kings_menagerie.sql for a realm's world database, and for every table given <out>/<same name> with our rows added, or put in
place of those it has. Everything else in the file stays as it is; that is checked. What the bonuses do is in
src/server/scripts/Custom/kings_menagerie.cpp. The items have no spell power on purpose: that comes
from the pets. With the best ones the set stays a little below the realm's own PvP sets.
"""
import struct
import sys
from pathlib import Path

SET, SET_NAME = 1080, "The King's Menagerie"
ALL_TEXT = 16712190                                            # the mask behind a text in sixteen languages
STAMINA, INTELLECT, SPIRIT = 7, 5, 6

# entry, name, slot, look, armor, Intellect, Spirit, Stamina, yellow text
ITEMS = [
    (305920, "King's Crown", 1, 26224, 71, 20, 14, 15, "Long live the King, and all the King's little friends."),
    (305921, "King's Mantle", 3, 26229, 64, 15, 10, 11, "They went far to bring you this."),
    (305922, "King's Robe", 20, 26226, 89, 20, 14, 15, "Won in the ring, by somebody very small."),
    (305923, "King's Cuffs", 9, 26216, 35, 9, 8, 7, "All six games, and the cards are still up there."),
    (305924, "King's Petting Gloves", 10, 26222, 52, 13, 11, 10, "For a pet that has grown too big for one hand."),
    (305925, "King's Treat Belt", 6, 26221, 46, 13, 9, 9, "Smells of redberries."),
    (305926, "King's Leggings", 7, 26223, 76, 19, 14, 14, "Hard to keep up with."),
    (305927, "King's Slippers", 8, 26225, 58, 13, 11, 10, "Twenty-five pets have slept in them."),
]
# what the keeper of the Pet Garden says above the list of the pieces (kings_menagerie.cpp)
TEXT = ("Eight pieces, made for one person only, and that is you! Every part of the garden has one of them to give: your pets, the field, my games, "
        "the roads they travel, the track and the ring.$B$BThe more pets you have and the better you raise them, the more the set can do.")
# pieces, spell
BONUSES = [(2, 94720), (4, 94721), (6, 94722), (8, 94723)]

PASSIVE = 0x40 | 0x80                                          # and not in the spell book
CAT, STOMP = 10673, 20549                                      # whose icons they take: Bombay Cat, War Stomp
AURA, DAMAGE = 6, 2
DUMMY, PERIODIC_DUMMY, MOD_STAT, SPELL_DAMAGE, SPELL_HEALING = 4, 226, 29, 13, 135
# the bites: no line of sight or stealth needed, no crit, no spell power, always hit, set nothing off, push no cast back
BITE = {5: 0x20, 6: 0x4 | 0x20000000, 7: 0x10000 | 0x40000 | 0x80000 | 0x20000000, 11: 0x40, 46: 13, 71: DAMAGE, 74: 1, 86: 6}


def bonus(aura, period=0):
    return {4: PASSIVE, 40: 21, 46: 1, 71: AURA, 86: 1, 95: aura, 98: period}


# id: name, text, icon of, fields by their number in DBCStructure.h's SpellEntry
SPELLS = {
    94720: ("Royal Escort", "In combat, the best trained of your companion pets fights at your side. In the Pet Garden it learns to bite harder (Power) and more often (Run).",
            CAT, bonus(PERIODIC_DUMMY, 1000)),
    94721: ("Royal Lessons", "Your ten best pets lend you what they have learned in the Pet Garden: up to 40 Stamina (by their Stamina), 20 Intellect (Fly), 20 Spirit (Swim) and 100 spell power (Power).", CAT, bonus(DUMMY)),
    94722: ("Royal Court", "The more companion pets you own, the more of them fight at your side: 4 if you own 16, 7 if you own 49, 10 if you own 100.", CAT, bonus(DUMMY)),
    94723: ("Royal Stampede", "Once a minute in combat, up to 25 of your companion pets stampede through your target.", STOMP, bonus(DUMMY)),
    94724: ("Lent by Your Pets", "", CAT, {4: PASSIVE, 40: 21, 46: 1, 71: AURA, 72: AURA, 73: AURA, 86: 1, 87: 1, 88: 1, 95: MOD_STAT, 96: MOD_STAT, 97: MOD_STAT, 110: 2, 111: 3, 112: 4}),
    94725: ("Nibble", "", CAT, BITE),
    94726: ("Stampede", "", STOMP, BITE),
    94727: ("Lent by Your Pets", "", CAT, {4: PASSIVE, 40: 21, 46: 1, 71: AURA, 72: AURA, 86: 1, 87: 1, 95: SPELL_DAMAGE, 96: SPELL_HEALING, 110: 126}),
}


class Table:
    def __init__(self, path):
        self.name, data = path.name, path.read_bytes()
        magic, count, self.fields, self.size, strings = struct.unpack_from("<4s4I", data)
        assert magic == b"WDBC" and self.fields * 4 == self.size, path
        self.rows = [data[20 + i * self.size:20 + (i + 1) * self.size] for i in range(count)]
        self.text = bytearray(data[20 + count * self.size:])
        assert len(self.text) == strings, path
        self.before, self.at = list(self.rows), {struct.unpack_from("<I", row)[0]: i for i, row in enumerate(self.rows)}

    def string(self, value):
        if not value:
            return 0
        raw = value.encode() + b"\0"
        found = self.text.find(b"\0" + raw)
        if found >= 0:
            return found + 1
        self.text += raw
        return len(self.text) - len(raw)

    def put(self, row):
        row = struct.pack(f"<{self.fields}I", *(value & 0xFFFFFFFF for value in row))
        key = struct.unpack_from("<I", row)[0]
        if key in self.at:
            self.rows[self.at[key]] = row
        else:
            self.at[key] = len(self.rows)
            self.rows.append(row)

    def value(self, key, field):
        return struct.unpack_from("<I", self.rows[self.at[key]], field * 4)[0]

    def save(self, out, ours):
        for i, row in enumerate(self.before):
            assert self.rows[i] == row or struct.unpack_from("<I", row)[0] in ours, f"{self.name}: row {i} changed"
        (out / self.name).write_bytes(struct.pack("<4s4I", b"WDBC", len(self.rows), self.fields, self.size, len(self.text)) + b"".join(self.rows) + self.text)
        print(f"{self.name}: {len(self.before)} rows before, {len(self.rows)} now")


def spells(table):
    assert table.fields == 234
    for key, (name, text, like, fields) in SPELLS.items():
        row = [0] * 234
        row[0] = key
        row[28], row[35], row[68], row[225] = 1, 101, -1, 1                    # instant, always, no item needed, physical
        row[133] = table.value(like, 133)
        row[136], row[170] = table.string(name), table.string(text)
        row[152] = row[169] = row[186] = row[203] = ALL_TEXT
        row[215] = -1
        row[216] = row[217] = row[218] = 0x3F800000                            # 1.0
        for field, value in fields.items():
            row[field] = value
        table.put(row)


def items(table):
    assert table.fields == 8
    for entry, _, slot, look, *_ in ITEMS:
        table.put([entry, 4, 1, -1, 7, look, slot, 0])


def itemsets(table):
    assert table.fields == 53
    row = [0] * 53
    row[0], row[1], row[17] = SET, table.string(SET_NAME), ALL_TEXT
    for i, item in enumerate(ITEMS):
        row[18 + i] = item[0]
    for i, (pieces, spell) in enumerate(BONUSES):
        row[35 + i], row[43 + i] = spell, pieces
    table.put(row)


def sql():
    def text(value):
        return "'" + value.replace("'", "''") + "'" if isinstance(value, str) else str(value)

    def insert(table, row):
        return f"INSERT INTO {table} ({', '.join('`' + name + '`' for name in row)}) VALUES ({', '.join(map(text, row.values()))});"

    first, last = ITEMS[0][0], ITEMS[-1][0]
    lines = ["-- Made by tools/kingsmenagerie/make_set.py", f"DELETE FROM item_template WHERE entry BETWEEN {first} AND {last};", f"DELETE FROM item_set_names WHERE entry BETWEEN {first} AND {last};",
             f"DELETE FROM spell_script_names WHERE spell_id IN ({', '.join(map(str, SPELLS))});", f"DELETE FROM spell_bonus_data WHERE entry IN ({', '.join(map(str, SPELLS))});"]
    for entry, name, slot, look, armor, intellect, spirit, stamina, yellow in ITEMS:
        lines.append(insert("item_template", {                                    # worth nothing: a lost one is given again
            "entry": entry, "class": 4, "subclass": 1, "SoundOverrideSubclass": -1, "name": name, "displayid": look, "Quality": 4, "BuyCount": 1, "SellPrice": 0, "maxcount": 1,                  # lost ones are given again
           
            "InventoryType": slot, "AllowableClass": -1, "AllowableRace": -1, "ItemLevel": 60, "RequiredLevel": 60, "stackable": 1, "StatsCount": 3,
            "stat_type1": INTELLECT, "stat_value1": intellect, "stat_type2": SPIRIT, "stat_value2": spirit, "stat_type3": STAMINA, "stat_value3": stamina,
            "armor": armor, "bonding": 1, "description": yellow, "Material": 7, "itemset": SET, "RequiredDisenchantSkill": -1, "VerifiedBuild": 12340}))
        lines.append(insert("item_set_names", {"entry": entry, "name": name, "InventoryType": slot, "VerifiedBuild": 12340}))
    lines.append(insert("spell_script_names", {"spell_id": 94720, "ScriptName": "spell_kings_menagerie"}))
    for key in (94725, 94726):
        lines.append(insert("spell_bonus_data", {"entry": key, "direct_bonus": 0, "dot_bonus": 0, "ap_bonus": 0, "ap_dot_bonus": 0, "comments": "King's Menagerie: nothing makes the pets stronger but training"}))
    lines += ["DELETE FROM npc_text WHERE ID = 947200;", insert("npc_text", {"ID": 947200, "text0_0": TEXT, "text0_1": TEXT, "Probability0": 1, "VerifiedBuild": 12340})]
    return "\n".join(lines) + "\n"


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    (out / "kings_menagerie.sql").write_bytes(sql().encode())
    makers = {"Item.dbc": (items, {item[0] for item in ITEMS}), "ItemSet.dbc": (itemsets, {SET}), "Spell.dbc": (spells, set(SPELLS))}
    for path in map(Path, sys.argv[2:]):
        assert path.resolve().parent != out.resolve(), "out has to be another folder"
        make, ours = makers[path.name]
        table = Table(path)
        make(table)
        table.save(out, ours)


main()
