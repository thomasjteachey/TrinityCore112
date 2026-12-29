"""Stage the stacked Plainsrunning buff text in Eternity's client Spell.dbc."""

import argparse
from pathlib import Path
import struct


SPEED_AURA = 1299038
TOOLTIP = 187  # enUS aura description
HEADER = struct.Struct("<4s4I")
ROW = struct.Struct("<234I")
U32 = struct.Struct("<I")


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    start = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 234, ROW.size) or start + strings != len(data):
        raise ValueError("Expected a 3.3.5 Spell.dbc")

    matches = [i for i in range(HEADER.size, start, size) if U32.unpack_from(data, i)[0] == SPEED_AURA]
    if len(matches) != 1:
        raise ValueError("Expected one Eternity Plainsrunning speed aura")
    pos = matches[0]
    row = ROW.unpack_from(data, pos)
    # Mados scales $s1 by the actual stack count for cumulative auras.
    if row[49] <= 1 or (row[71], row[95]) != (6, 31):
        raise ValueError("Plainsrunning no longer stacks a movement speed effect in slot 1")
    text = b"Movement speed increased by $s1%.\0"
    if data.startswith(text, start + row[TOOLTIP]):
        return data
    if not data.startswith(b"Movement speed increased by 2%.\0", start + row[TOOLTIP]):
        raise ValueError("Review the changed Plainsrunning tooltip before replacing it")

    # Other spells can share the old string. Redirect only the speed aura.
    result = bytearray(data)
    U32.pack_into(result, pos + TOOLTIP * 4, strings)
    result.extend(text)
    U32.pack_into(result, 16, strings + len(text))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Spell.dbc extracted from the published eternity.MPQ")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
