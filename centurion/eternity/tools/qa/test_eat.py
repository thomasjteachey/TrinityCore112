"""Check that tournament Eat changes only its own spell name."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_eat import HEADER, ROW, patch


def spell(key, name):
    fields = [0] * 234
    fields[0], fields[136] = key, name
    return ROW.pack(*fields)


def table(*rows):
    strings = b"\0Food\0Eat\0Drink\0"
    return HEADER.pack(b"WDBC", len(rows), 234, ROW.size, len(strings)) + b"".join(rows) + strings


class EatTest(unittest.TestCase):
    def test_only_tournament_food_changes(self):
        others = spell(433, 1), spell(1302229, 6), spell(22734, 10)
        fixed = patch(table(spell(29073, 1), *others))
        self.assertEqual(fixed, table(spell(29073, 6), *others))
        self.assertEqual(patch(fixed), fixed)

    def test_reject_unexpected_data(self):
        food = spell(29073, 1)
        for data in (table(), table(food, food), table(spell(29073, 10)), table(food)[:-1]):
            with self.assertRaises(ValueError):
                patch(data)


if __name__ == "__main__":
    unittest.main()
