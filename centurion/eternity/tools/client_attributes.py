#!/usr/bin/env python3
"""Forever's attribute words as a 3.3.5 Spell.dbc row may carry them.

The build copies Forever's eight attribute words into the 3.3.5 fields (4-11). Two bits of the third word
(AttributesExB, field 6) mean something else to the 3.3.5 client: when a character learns a spell with 0x100 or
0x8000 there, CGSpellBook puts it on hold ("Spell is not ready yet") and nothing ever lifts the hold, so the spell
can never be cast. Stock and Centurion rows have neither bit and the server does not read them.

build_data.py converts with attribute_words() and audit.py compares with it, so the two agree.

  python client_attributes.py <Spell.dbc> ...           how many spells of each file have a bit (exit code 1 if any)
  python client_attributes.py --clear <Spell.dbc> ...   clears the bits in place; nothing else in the file changes
"""
import struct
import sys

U32 = 0xFFFFFFFF
F_EXB = 6                    # AttributesExB in the row
EXB_ON_HOLD = 0x8100


def attribute_words(words):
    """Forever's eight words, without the bits that would put the spell on hold in the client."""
    out = [w & U32 for w in words]
    out[2] &= ~EXB_ON_HOLD
    return out


def scan(blob, clear=False):
    """The ids of the spells with a bit set; clear=True also removes it (blob must be a bytearray)."""
    magic, count, fields, size, _ = struct.unpack_from('<4s4I', blob, 0)
    assert magic == b'WDBC' and (fields, size) == (234, 936), 'not a 3.3.5 Spell.dbc'
    ids = []
    for o in range(20, 20 + count * size, size):
        v, = struct.unpack_from('<I', blob, o + 4 * F_EXB)
        if v & EXB_ON_HOLD:
            ids.append(struct.unpack_from('<I', blob, o)[0])
            if clear:
                struct.pack_into('<I', blob, o + 4 * F_EXB, v & ~EXB_ON_HOLD)
    return ids


def main(args):
    clear = '--clear' in args
    left = 0
    for path in (a for a in args if a != '--clear'):
        with open(path, 'rb') as fh:
            blob = bytearray(fh.read())
        ids = scan(blob, clear)
        if clear and ids:
            with open(path, 'wb') as fh:
                fh.write(blob)
        print('%s: %d spells %s%s' % (path, len(ids), 'cleared' if clear else 'on hold', (' (%s ...)' % ', '.join(map(str, ids[:8]))) if ids else ''))
        left += 0 if clear else len(ids)
    return 1 if left else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
