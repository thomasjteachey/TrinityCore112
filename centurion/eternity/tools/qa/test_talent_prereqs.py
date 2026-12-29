"""Regression checks for Eternity's Talent.dbc correction."""

from graphlib import CycleError
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stage_talent_prereqs import HEADER, ROW, patch


def talent(tid, spell, *prereqs, tab=361):
    row = [0] * 23
    row[0], row[1], row[4] = tid, tab, spell
    row[13:13 + len(prereqs)] = prereqs
    return ROW.pack(*row)


def table(*other, second=3120):
    rows = [talent(3111, 19596), talent(3117, 19577, 3111, second),
            talent(3120, 19574, 3117), *other]
    return HEADER.pack(b"WDBC", len(rows), 23, ROW.size, 1) + b"".join(rows) + b"\0"


class TalentPrereqTest(unittest.TestCase):
    def test_only_reverse_link_removed(self):
        fixed = patch(table())
        self.assertEqual(fixed, table(second=0))
        self.assertEqual(patch(fixed), fixed)

    def test_reject_changed_requirement(self):
        with self.assertRaisesRegex(ValueError, "Intimidation"):
            patch(table(second=3111))

    def test_check_other_trees_and_all_slots(self):
        with self.assertRaises(CycleError):
            patch(table(talent(1, 101, 2, tab=7), talent(2, 102, 0, 3, tab=7),
                        talent(3, 103, 0, 0, 1, tab=7)))

    def test_self_cycle(self):
        with self.assertRaises(CycleError):
            patch(table(talent(1, 101, 1)))


if __name__ == "__main__":
    unittest.main()
