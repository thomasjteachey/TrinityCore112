"""Stage Forever's Feral Charge (Cat) in Eternity's Feral Combat spellbook."""

import argparse
from pathlib import Path
import struct


HEADER = struct.Struct("<4s4I")
ROW = struct.Struct("<14I")
FERAL_CHARGE = 1238122
CAT = 414924


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    end = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 14, ROW.size) or end + strings != len(data):
        raise ValueError("Expected a 3.3.5 SkillLineAbility.dbc")

    rows = list(ROW.iter_unpack(data[HEADER.size:end]))
    # Match the talent's druid mask and manual acquisition. Learning the skill
    # line itself must never grant the leap to druids without the talent.
    talent = [r[1:] for r in rows if r[2] == FERAL_CHARGE]
    if talent != [(134, FERAL_CHARGE, 0, 1024, 0, 0, 1, 0, 0, 0, 0, 0, 0)]:
        raise ValueError("Expected Eternity's Feral Charge talent on Feral Combat")
    cat = (134, CAT, *talent[0][2:])
    existing = [r[1:] for r in rows if r[2] == CAT]
    if existing:
        if existing != [cat]:
            raise ValueError("Review existing Feral Charge (Cat) entries")
        return data

    header = HEADER.pack(magic, count + 1, fields, size, strings)
    addition = ROW.pack(max(r[0] for r in rows) + 1, *cat)
    return header + data[HEADER.size:end] + addition + data[end:]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="SkillLineAbility.dbc from tc-eternity or eternity.MPQ")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
