"""Verify the staged distance changes against the matching SpellRadius.dbc."""

import argparse
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_radius_tooltips import DESCRIPTION, EDITS, HEADER, ROW, TOOLTIP, U32, patch
from stage_piercing_howl import PIERCING_HOWL


YARDS = {
    3: (63368,),
    5: (37266, 61974),
    6: (38471, 38472, 64060, 64071, 64072, 64073),
    7: (37863,),
    8: (34341, 36721, 37799, 41587, 44146, 44198, 44199, 46768),
    10: (PIERCING_HOWL, 51426, 51427, 51428, 51429, 56158, 56281, 59618, 60848,
         60849, 63721, 63722, 64369, 1221416, 1269508, 1297109),
    12: (46218,),
    15: (34342, 35369, 38829, 42055, 44196),
    20: (37959, 39051, 43249, 401877),
    30: (63510, 1245154, 1269585),
    40: (63514, 63531, 1310285),
    45: (36887, 38845, 38850, 39005),
    50: (1283843, 1290983),
    55: (32264,),
    60: (1263086,),
    99: (31970,),
}


def check(source, staged, radius_data):
    assert patch(source) == staged
    assert patch(staged) == staged
    magic, count, fields, size, strings = HEADER.unpack_from(radius_data)
    assert (magic, fields, size) == (b"WDBC", 4, 16)
    radii = {r[0]: r[1] for r in struct.iter_unpack("<Ifff", radius_data[HEADER.size:HEADER.size + count * size])}

    expected = {spell: [yards] for yards, spells in YARDS.items() for spell in spells}
    expected.update({59506: [50, 50], 60966: [50, 50], 1244416: [20, 15]})
    chains = {32445, 53638}
    presence = {70994, 71962, 71963, 71964}
    allowed = set(EDITS) | {(PIERCING_HOWL, DESCRIPTION)}
    assert {i for i, field in allowed if field == DESCRIPTION} == set(expected) | chains | presence
    assert len(allowed) == 81

    _, count, _, size, strings = HEADER.unpack_from(staged)
    start = HEADER.size + count * size
    assert start + strings == len(staged)
    positions = {U32.unpack_from(staged, pos)[0]: pos for pos in range(HEADER.size, start, size)}
    restored = bytearray(staged[:len(source)])
    restored[16:20] = source[16:20]
    for spell, field in allowed:
        # Undo only the allowed pointers. Every other byte of the input,
        # including all strings that may have other users, must survive.
        pointer = positions[spell] + field * U32.size
        restored[pointer:pointer + 4] = source[pointer:pointer + 4]
        offset = start + U32.unpack_from(staged, pointer)[0]
        text = staged[offset:staged.index(0, offset)].decode()
        assert not re.search(r"\$\d*[rR]\d?\b", text), spell
        values = []
        for ref, effect in re.findall(r"\$(\d*)a([123])", text):
            row = ROW.unpack_from(staged, positions[int(ref or spell)])
            values.append(radii[row[91 + int(effect)]])
        if field == DESCRIPTION:
            assert values == expected.get(spell, []), (spell, values)
        elif spell in (64060, 64071, 64072, 64073):
            assert field == TOOLTIP and values == [6]
        if spell in chains:
            assert "10 yards of the previous target" in text
        if spell in presence:
            assert "pack" not in text and "yards" not in text
    assert restored == source

    # Fail closed if a wrapper no longer invokes the reviewed impact.
    changed = bytearray(source)
    U32.pack_into(changed, positions[37266] + 116 * U32.size, 37864)
    try:
        patch(changed)
    except ValueError as error:
        assert "37266" in str(error)
    else:
        raise AssertionError("Accepted a different Disease Cloud trigger")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("staged", type=Path)
    parser.add_argument("radius", type=Path)
    args = parser.parse_args()
    check(args.source.read_bytes(), args.staged.read_bytes(), args.radius.read_bytes())
    print("Verified 68 spells including Piercing Howl, byte preservation and repeat staging")
