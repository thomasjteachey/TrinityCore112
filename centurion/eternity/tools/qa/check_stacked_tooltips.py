"""Check a staged Eternity Spell.dbc against the extracted original."""

import argparse
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_stacked_tooltips import DOSE, EDITS, HEADER, ROW, TOOLTIP, U32, patch
from stage_plainsrunning import SPEED_AURA


def check(source, staged):
    assert patch(source) == staged
    assert patch(staged) == staged
    _, count, _, size, _ = HEADER.unpack_from(source)
    start = HEADER.size + count * size
    # Revert only the allowed pointers and header size. The remaining bytes,
    # including every old string and the spellbook descriptions, must match.
    restored = bytearray(staged[:len(source)])
    restored[16:20] = source[16:20]
    rows = {}
    for pos in range(HEADER.size, start, size):
        spell = U32.unpack_from(source, pos)[0]
        if spell in EDITS or spell in (DOSE, SPEED_AURA):
            rows[spell] = ROW.unpack_from(staged, pos)
            if spell != DOSE:
                field = pos + TOOLTIP * 4
                restored[field:field+4] = source[field:field+4]
    assert restored == source

    def text(spell):
        offset = start + rows[spell][TOOLTIP]
        return staged[offset:staged.index(0, offset)].decode()

    # Mados reads a fixed effect as base points + 1, then scales even a
    # cross-spell reference by the stack count of the aura being inspected.
    def amount(spell, effect, per_stack, cap, ref=None):
        assert rows[spell][49] == cap
        token = f"${ref or ''}s{effect}"
        assert token in text(spell), spell
        row = rows[ref or spell]
        i = effect - 1
        assert (row[74+i], row[77+i]) == (1, 0)
        value, = struct.unpack("<i", U32.pack(row[80+i]))
        assert abs(value + 1) == per_stack, spell

    amount(SPEED_AURA, 1, 2, 30)
    for spell in (1311703, 1311704, 1311705, 1328198, 1328206):
        amount(spell, 3, 1, 3)
        assert "$s3 $lcopy:copies;" in text(spell)
    amount(1251993, 1, 325, 99, DOSE)
    amount(94303, 1, 10, 5)
    amount(94303, 2, 10, 5)
    amount(94463, 1, 5, 15)
    assert "per stack" not in text(94303) and "each application" not in text(94463)
    amount(70782, 1, 20, 4)
    amount(92124, 1, 40, 10)
    assert rows[92124][98] == 5000 and "$t1" in text(92124) and "360" not in text(92124)
    for spell, cap in ((94464, 3), (94466, 6), (94469, 3), (94470, 2)):
        amount(spell, 1, 1, cap)
        assert re.search(r"\$s1 [^$]*\$l\w+:\w+;", text(spell)), spell
    for spell in (94465, 94467):
        assert "party" in text(spell) and "$s" not in text(spell)
    print(f"Verified {len(EDITS)+1} aura descriptions across {count} rows.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("staged", type=Path)
    args = parser.parse_args()
    check(args.source.read_bytes(), args.staged.read_bytes())
