"""Stage the Piercing Howl description from Eternity's own Spell.dbc."""

import argparse
from pathlib import Path

from stage_plainsrunning import HEADER, ROW, U32


PIERCING_HOWL = 12323
DESCRIPTION = 170  # enUS spell description, also used by the talent pane
OLD = b"Causes all enemies within $a2 yds to be Dazed, reducing movement speed by $s1% for $d.\0"
NEW = OLD.replace(b"$a2", b"$a1")


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    start = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 234, ROW.size) or start + strings != len(data):
        raise ValueError("Expected a 3.3.5 Spell.dbc")

    matches = [pos for pos in range(HEADER.size, start, size)
               if U32.unpack_from(data, pos)[0] == PIERCING_HOWL]
    if len(matches) != 1:
        raise ValueError("Expected exactly one Piercing Howl spell")
    pos = matches[0]
    row = ROW.unpack_from(data, pos)
    # Effect 1 applies the movement slow and supplies its radius. Effect 2 is empty.
    if (row[71], row[72], row[95]) != (6, 0, 33) or not row[92] or row[93]:
        raise ValueError("Review Piercing Howl's effects and radius indices")
    offset = start + row[DESCRIPTION]
    if data.startswith(NEW, offset):
        return data
    if not data.startswith(OLD, offset):
        raise ValueError("Unexpected Piercing Howl description")

    # Other records can share the old string. Redirect just this description.
    result = bytearray(data)
    U32.pack_into(result, pos + DESCRIPTION * U32.size, strings)
    result.extend(NEW)
    U32.pack_into(result, 16, strings + len(NEW))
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
