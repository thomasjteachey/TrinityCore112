"""Give Eternity the same Shoot skill rewards as Centurion.

Stage SkillLineAbility.dbc for tc-eternity and eternity.MPQ separately.
Run again after a full conversion of the Forever skill lines.
"""

import argparse
from pathlib import Path
import struct


HEADER = struct.Struct("<4s4I")
ROW = struct.Struct("<14I")
SHOOT = 3018
WEAPON_SHOTS = {45: 2480, 46: 7918, 226: 7919}  # Bow, gun, crossbow


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    end = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 14, ROW.size) or end + strings != len(data):
        raise ValueError("Expected a 3.3.5 SkillLineAbility.dbc")

    result = bytearray(data)
    seen = set()
    for pos in range(HEADER.size, end, size):
        row = ROW.unpack_from(data, pos)
        skill, spell = row[1:3]
        if spell != SHOOT and spell not in WEAPON_SHOTS.values():
            continue
        # All races, warriors and rogues, automatic at skill rank 1.
        # Keep the row IDs and every other field intact, including Auto Shot
        # and the separate wand Shoot (5019).
        if (skill not in WEAPON_SHOTS or skill in seen or spell not in (WEAPON_SHOTS[skill], SHOOT)
                or row[3:] != (0, 9, 0, 0, 1, 0, 1, 0, 0, 0, 0)):
            raise ValueError(f"Review unexpected Shoot reward {row}")
        seen.add(skill)
        struct.pack_into("<I", result, pos + 8, SHOOT)
    if seen != WEAPON_SHOTS.keys():
        raise ValueError("Missing a bow, gun or crossbow reward")
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="SkillLineAbility.dbc from tc-eternity or eternity.MPQ")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
