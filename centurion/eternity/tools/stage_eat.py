"""Stage tournament Eat for tc-eternity and eternity.MPQ from their own Spell.dbc files."""

import argparse
from pathlib import Path

from stage_plainsrunning import HEADER, ROW, U32


TOURNAMENT_FOOD = 29073
NAME = 136  # enUS spell name


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    start = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 234, ROW.size) or start + strings != len(data):
        raise ValueError("Expected a 3.3.5 Spell.dbc")

    matches = [pos for pos in range(HEADER.size, start, size)
               if U32.unpack_from(data, pos)[0] == TOURNAMENT_FOOD]
    if len(matches) != 1:
        raise ValueError("Expected exactly one tournament Food spell")
    field = matches[0] + NAME * U32.size
    old = start + U32.unpack_from(data, field)[0]
    if data.startswith(b"Eat\0", old):
        return data
    if not data.startswith(b"Food\0", old):
        raise ValueError("Unexpected tournament Food name")

    # Reuse the existing Eat string. Other spells can share the Food string.
    eat = data.index(b"\0Eat\0", start) + 1
    result = bytearray(data)
    U32.pack_into(result, field, eat - start)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Eternity server or client Spell.dbc")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
