"""Regression checks for Eternity's shared Shoot reward."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_shoot import HEADER, ROW, patch


def reward(key, skill, spell, classes=9, method=1):
    return ROW.pack(key, skill, spell, 0, classes, 0, 0, 1, 0, method, 0, 0, 0, 0)


def table(*rows):
    return HEADER.pack(b"WDBC", len(rows), 14, ROW.size, 1) + b"".join(rows) + b"\0"


class ShootTest(unittest.TestCase):
    def test_only_the_three_weapon_rewards_change(self):
        def skills(bow, gun, crossbow):
            return table(reward(2935, 228, 5019, 400, 2), reward(25303, 45, bow),
                         reward(22742, 163, 75, 4, 2), reward(25304, 46, gun),
                         reward(25329, 226, crossbow))

        fixed = patch(skills(2480, 7918, 7919))
        self.assertEqual(fixed, skills(3018, 3018, 3018))
        self.assertEqual(patch(fixed), fixed)

    def test_reject_unexpected_grants(self):
        bow, gun = reward(1, 45, 2480), reward(2, 46, 7918)
        for extra in ((), (reward(3, 226, 7919, 13),), (reward(3, 226, 7918),),
                      (reward(3, 226, 7919), reward(4, 45, 3018))):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                patch(table(bow, gun, *extra))


if __name__ == "__main__":
    unittest.main()
