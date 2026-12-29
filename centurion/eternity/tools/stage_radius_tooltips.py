"""Stage Eternity's distance tooltips, including the earlier Piercing Howl fix."""

import argparse
from pathlib import Path
import re

import stage_piercing_howl
from stage_piercing_howl import DESCRIPTION, HEADER, ROW, U32
from stage_plainsrunning import TOOLTIP


# Replace reviewed fragments only. Cast range ($r) is independent of
# effect radius ($a), even when followed by an effect number.
EDITS = {}


def edit(spell, old, new, field=DESCRIPTION):
    key = (spell, field)
    if key in EDITS:
        raise ValueError(f"Duplicate edit {key}")
    EDITS[key] = old, new


for spell in (32264, 34341, 34342, 35369, 36721, 36887, 38829, 38845, 38850,
              39005, 39051, 41587, 43249, 44196, 44198, 44199, 46218, 46768, 1269508):
    edit(spell, "within $r1 ", "within $a1 ")
for spell in (31970, 37799, 44146, 59618):
    edit(spell, "within $r1", "within $a1 yards")
edit(37959, "within $r2 yards", "within $a2 yards")
edit(1245154, "within $R1 for", "within $a1 yards for")
edit(1263086, "within $2r yds", "within $a2 yds")
edit(1269585, "within $r1 yds to run in fear for $t1 sec.", "within $a1 yds to run in fear for $d.")
edit(1283843, "within $R yds", "within $a1 yds")
edit(1290983, "within $r yds", "within $a3 yds")
edit(1310285, "within $R1 yds into a satyr for $D sec.", "within $a1 yds into a satyr for $d.")
# eternity_spell_health_percent_damage converts effect 2 to % of max health.
edit(1244416, "Deals $S2 Physical damage to all players within $r, stunning them for $d.",
     "Deals Physical damage equal to $s2% of maximum health to players within $a2 yards. "
     "Stuns players within $a1 yards for $d.")

edit(1297109, "in a $a2 yard radius", "in a $a1 yard radius")
for spell in (51426, 51427, 51428, 51429, 63510, 63514, 63531):
    edit(spell, "within $a1 yards", "within $a2 yards")

# For wrappers, point radius and corresponding amounts at the actual effect.
TRIGGERS = {
    37266: 37267, 37863: 37864, 38471: 38924, 42055: 42052, 56158: 56159,
    59506: 59534, 60966: 60967, 60848: 60849, 63722: 63721, 61974: 64320,
    64060: 62285, 64071: 62931, 64072: 63239, 64073: 63552, 64369: 64381,
    63347: 63346, 63369: 63368, 1410094: 1221416, 71963: 70995, 71964: 70995,
}
for spell in (37266, 37863):
    tick = TRIGGERS[spell]
    edit(spell, "causing $37864s1 Nature damage to enemies within  $37864r1 every",
         f"causing ${tick}s1 Nature damage to enemies within ${tick}a1 yards every")
edit(37266, "$37864s1 Nature damage", "$37267s1 Nature damage", TOOLTIP)
for spell, ref in ((38471, "38924"), (38472, "")):
    edit(spell, "$s1 nature damage to nearby enemies within $r1 and $s2 Nature damage every $t2.",
         f"${ref}s1 Nature damage to enemies within ${ref}a1 yards and ${ref}s2 Nature damage every ${ref}t2 sec.")
edit(42055, "$s1 Fire damage to nearby enemies with $a1 yds", "$42052s1 Fire damage to enemies within $42052a1 yds")
for spell in (59506, 60966):
    edit(spell, "within $a1 yards", f"within ${TRIGGERS[spell]}a1 yards")
for spell in (60848, 60849, 63721, 63722):
    impact = TRIGGERS.get(spell, spell)
    edit(spell, "$60849s1 Shadow damage to all enemies within $60489a1 yards",
         f"${impact}s1 Shadow damage to all enemies within ${impact}a1 yards")
for spell in (64060, 64071, 64072, 64073):
    for field in (DESCRIPTION, TOOLTIP):
        edit(spell, "$s1 Nature damage to enemies within $a1 yards",
             f"${TRIGGERS[spell]}s1 Nature damage to enemies within ${TRIGGERS[spell]}a1 yards", field)
edit(61974, "$s1% of all friendly and enemy targets within $a1 yards",
     "$64320s1% for all friendly and enemy targets within $64320a1 yards")
edit(64369, "$s1% to all members of the pack within $a1 yards",
     "$64381s1% to all members of the pack within $64381a1 yards")
for spell in (61974, 64369):
    edit(spell, "$s1%", f"${TRIGGERS[spell]}s1%", TOOLTIP)

# The priest script queries 401880. Ahn'kahet counts targets of 56159
# before applying 56281. Kologarn casts 63347 alongside the visual 63369.
edit(401877, "within $a1 yards", "within $401880a1 yards")
edit(56158, "by $s1% for each Swarmer within $a1 yds", "by $56281s1% for each Swarmer within $56159a1 yds")
# Mados already scales $s1 by the stack count on the applied buff.
edit(56281, "Increases the damage and attack speed of all nearby Swarmers by $s1% for each Swarmer within $a1 yds.",
     "Increases damage and attack speed by $s1% based on the number of Swarmers within $56159a1 yards.")
edit(56158, "$s1% due to proximity", "$56281s1% due to proximity", TOOLTIP)
edit(63368, "$s1 Nature damage to enemies within $a1 yards", "$63346s1 Arcane damage to enemies within $63346a1 yards")
edit(63368, "$s2 Nature damage per second", "$63346s1 Arcane damage per second", TOOLTIP)
# spell_linked_spell links the actual flare to 1410094, which casts 1221416.
edit(1221416, "within $a1 yards of the targeted area, and staves off magical darkness for $d.",
     "within $1221404a1 yards of the targeted area, and staves off magical darkness for $1221404d.")

# SearchChainTargets uses 10 yards per jump for damaging magic chains.
for spell in (32445, 53638):
    edit(spell, "Sends bolts of holy power in all directions, causing $s1 Holy damage to all targets within $a1 yds,",
         "Deals $s1 Holy damage and jumps to enemies within 10 yards of the previous target,")
# Lana'thel's normal variants are dummy records. Heroic variants target
# the queen through 70995, not nearby pack members.
for spell in (70994, 71962, 71963, 71964):
    text = ("This effect is only active on Heroic difficulty." if spell in (70994, 71962) else
            "Your presence strengthens Blood-Queen Lana'thel's Shroud of Sorrow.")
    edit(spell, "The presence of other members of the pack increases damage done by $s1% "
         "to all members of the pack within $a1 yards.", text)
    edit(spell, "Increases damage done by $s1%.", text, TOOLTIP)


def patch(data):
    result = bytearray(stage_piercing_howl.patch(data))
    _, count, _, size, _ = HEADER.unpack_from(result)
    start = HEADER.size + count * size
    positions = {}
    for pos in range(HEADER.size, start, size):
        spell = U32.unpack_from(result, pos)[0]
        if spell in positions:
            raise ValueError(f"Duplicate spell {spell}")
        positions[spell] = pos

    def row(spell):
        if spell not in positions:
            raise ValueError(f"Missing spell {spell}")
        return ROW.unpack_from(result, positions[spell])

    for spell, trigger in TRIGGERS.items():
        if row(spell)[116] != trigger:
            raise ValueError(f"Review trigger for {spell}")
    for spell in (32445, 53638):
        record = row(spell)
        if (record[71], record[104], record[213]) != (2, 10, 1):
            raise ValueError(f"Review Holy Wrath chain for {spell}")
    for spell in (70994, 71962):
        if row(spell)[71:74] != (3, 0, 0):
            raise ValueError(f"Review normal Presence of the Darkfallen {spell}")

    for (spell, field), (old, new) in EDITS.items():
        offset = start + row(spell)[field]
        text = result[offset:result.index(0, offset)].decode()
        for ref, effect in re.findall(r"\$(\d*)a([123])", new):
            source = row(int(ref or spell))
            index = int(effect) - 1
            if not source[71 + index] or source[92 + index] in (0, 36):
                raise ValueError(f"Review radius for {spell} from {source[0]}")
        if old not in text:
            if new in text:
                continue
            raise ValueError(f"Unexpected text for {spell} field {field}")
        # Append so other spells and locales sharing the old string are untouched.
        U32.pack_into(result, positions[spell] + field * U32.size, len(result) - start)
        result.extend(text.replace(old, new).encode() + b"\0")
    U32.pack_into(result, 16, len(result) - start)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Spell.dbc from eternity.MPQ or tc-eternity")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
