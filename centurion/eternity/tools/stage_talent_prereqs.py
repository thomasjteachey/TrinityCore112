"""Remove Eternity's reverse Bestial Wrath requirement and check every talent tree."""

import argparse
from graphlib import TopologicalSorter
from pathlib import Path
import struct


HEADER = struct.Struct("<4s4I")
ROW = struct.Struct("<23I")
SWIFTNESS, INTIMIDATION, WRATH = 3111, 3117, 3120


def patch(data):
    magic, count, fields, size, strings = HEADER.unpack_from(data)
    end = HEADER.size + count * size
    if (magic, fields, size) != (b"WDBC", 23, ROW.size) or end + strings != len(data):
        raise ValueError("Expected a 3.3.5 Talent.dbc")

    rows = list(ROW.iter_unpack(data[HEADER.size:end]))
    talents = {row[0]: row for row in rows}
    if len(talents) != count:
        raise ValueError("Duplicate talent ID")

    for tid, spell in ((SWIFTNESS, 19596), (INTIMIDATION, 19577), (WRATH, 19574)):
        if tid not in talents or talents[tid][1] != 361 or talents[tid][4] != spell:
            raise ValueError(f"Expected Eternity Beast Mastery talent {tid}")

    target = talents[INTIMIDATION]
    if target[13] != SWIFTNESS or target[14] not in (0, WRATH) or target[17] != 0:
        raise ValueError("Review Intimidation prerequisites")
    if talents[WRATH][13] != INTIMIDATION:
        raise ValueError("Review Bestial Wrath prerequisites")

    # Mados checks all three slots. The realm only reads the first one.
    updated = bytearray(data)
    offset = HEADER.size + rows.index(target) * ROW.size + 14 * 4
    struct.pack_into("<I", updated, offset, 0)

    graph = TopologicalSorter()
    for row in ROW.iter_unpack(updated[HEADER.size:end]):
        prereqs = [tid for tid in row[13:16] if tid]
        for tid in prereqs:
            if tid not in talents:
                raise ValueError(f"Talent {row[0]} requires missing talent {tid}")
        graph.add(row[0], *prereqs)
    graph.prepare()  # Raises CycleError with the offending path before writing.
    return bytes(updated)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Talent.dbc from tc-eternity or eternity.MPQ")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
