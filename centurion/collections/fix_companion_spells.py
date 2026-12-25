#!/usr/bin/env python3
"""Give the classic companion pets their summon effect back.

The spells of the pets that came from the 1.12 data still carry effect 97, which summoned a critter in 1.12. In 3.3.5
that number means something else (cast the buttons of a bar), so the server summons nothing and the client leaves the
pet out of its companion list. Creature and summon property of the rows are already the 3.3.5 ones; only the effect
number is wrong. A row is changed when it has 97 where the stock 3.3.5 file has 28 (summon) in the same slot, so the
shaman's three "Call of the ..." spells, whose 97 is right, stay as they are.

  python fix_companion_spells.py --stock <stock Spell.dbc> <Spell.dbc> ...           lists what is wrong (exit code 1)
  python fix_companion_spells.py --stock <stock Spell.dbc> --write <Spell.dbc> ...   corrects the files in place

Run it on both the server's file and the client's: they have to agree. Nothing else in a file changes.
"""
import argparse
import os
import struct
import sys

FIELDS, SIZE = 234, 936
F_EFFECT, F_MISC, F_MISC_B = 71, 110, 113
CRITTER_1_12, SUMMON = 97, 28


def rows(blob, path):
    """Spell id -> offset of its row."""
    magic, count, fields, size, _ = struct.unpack_from('<4s4I', blob, 0)
    if magic != b'WDBC' or (fields, size) != (FIELDS, SIZE):
        raise SystemExit('%s is not a 3.3.5 Spell.dbc' % path)
    return {struct.unpack_from('<I', blob, o)[0]: o for o in range(20, 20 + count * size, size)}


def field(blob, row, index):
    return struct.unpack_from('<I', blob, row + 4 * index)[0]


def wrong_effects(blob, own, stock, stock_rows):
    """(spell, slot, offset of the effect) of every effect that has to become a summon again."""
    for spell, row in sorted(own.items()):
        for slot in range(3):
            if field(blob, row, F_EFFECT + slot) != CRITTER_1_12 or spell not in stock_rows:
                continue
            if field(stock, stock_rows[spell], F_EFFECT + slot) != SUMMON:
                continue
            if not field(blob, row, F_MISC + slot):
                raise SystemExit('spell %d names no creature' % spell)
            if field(blob, row, F_MISC_B + slot) != field(stock, stock_rows[spell], F_MISC_B + slot):
                raise SystemExit('spell %d has another summon property than the stock file' % spell)
            yield spell, slot, row + 4 * (F_EFFECT + slot)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--stock', required=True)
    ap.add_argument('--write', action='store_true')
    ap.add_argument('files', nargs='+')
    a = ap.parse_args()
    with open(a.stock, 'rb') as fh:
        stock = fh.read()
    stock_rows = rows(stock, a.stock)
    left = 0
    for path in a.files:
        with open(path, 'rb') as fh:
            blob = bytearray(fh.read())
        found = list(wrong_effects(blob, rows(blob, path), stock, stock_rows))
        if a.write and found:
            for _, _, offset in found:
                struct.pack_into('<I', blob, offset, SUMMON)
            with open(path + '.new', 'wb') as fh:
                fh.write(blob)
            os.replace(path + '.new', path)
        else:
            left += len(found)
        print('%s: %d pet spells %s' % (path, len(found), 'corrected' if a.write else 'without their summon effect'))
    return 1 if left else 0


if __name__ == '__main__':
    sys.exit(main())
