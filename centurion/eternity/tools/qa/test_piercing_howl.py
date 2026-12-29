"""Check the Eternity talent description without changing spell effects or shared text."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_piercing_howl import HEADER, ROW, OLD, patch


def spell(key=12323, description=1, radii=(13, 0)):
    fields = [0] * 234
    fields[0], fields[71], fields[95], fields[170] = key, 6, 33, description
    fields[92:94] = radii
    return ROW.pack(*fields)


def table(*rows, strings=b"\0" + OLD):
    return HEADER.pack(b"WDBC", len(rows), 234, ROW.size, len(strings)) + b"".join(rows) + strings


class PiercingHowlTest(unittest.TestCase):
    def test_only_howl_uses_first_radius(self):
        other = spell(999)
        fixed = patch(table(other, spell()))
        strings = b"\0" + OLD
        expected = strings + OLD.replace(b"$a2", b"$a1")
        self.assertEqual(fixed, table(other, spell(description=len(strings)), strings=expected))
        self.assertEqual(patch(fixed), fixed)

    def test_reject_unexpected_data(self):
        for data in (table(), table(spell(), spell()), table(spell(radii=(0, 13))),
                     table(spell(), strings=b"\0Changed\0"), table(spell())[:-1]):
            with self.assertRaises(ValueError):
                patch(data)


if __name__ == "__main__":
    unittest.main()
