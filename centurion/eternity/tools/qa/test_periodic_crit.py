"""Run without installing or building a server."""
from pathlib import Path
import re
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from periodic_crit import CANT_CRIT, HEADER, PERIODIC_CAN_CRIT, eligible, header, periodic_rows


def misc(spell, attr8=PERIODIC_CAN_CRIT, attr2=0, difficulty=0):
    return dict(SpellID=spell, DifficultyID=difficulty, Attributes=[0, 0, attr2, 0, 0, 0, 0, 0, attr8])


def effect(spell, aura=3):
    return dict(SpellID=spell, DifficultyID=0, EffectAura=aura)


class PeriodicCritTest(unittest.TestCase):
    def test_rank_examples_from_forever(self):
        body = HEADER.read_text().split('spells[] =')[1].split('};')[0]
        ids = list(map(int, re.findall(r'\d+', body)))
        self.assertEqual(ids, sorted(set(ids)))
        self.assertEqual(header(ids), HEADER.read_text())
        for spell in (172, 25311, 589, 980, 348, 689, 1943, 1978, 1079, 1949, 11683, 11684,
                      2818, 2819, 11353, 11354, 25349, 458820, 1214170, 774, 139, 8936):
            self.assertIn(spell, ids)
        for spell in (5857, 12654, 12721, 37487, 400613, 425204, 412510):
            self.assertNotIn(spell, ids)

    def test_mixed_trigger_and_damage_do_not_require_inheritance(self):
        row = [0] * 234
        row[0] = 1949
        row[95:98] = [23, 3, 77]
        data = struct.pack('<4s4I234I', b'WDBC', 1, 234, 936, 0, *row)
        self.assertEqual(eligible(periodic_rows(data), {}, [misc(1949)], [effect(1949)]), {1949})
        with self.assertRaises(ValueError):
            list(periodic_rows(data[:-1]))

    def test_use_source_id_and_default_difficulty(self):
        rows = [(10, {53}, 0, 0), (11, {89}, 0, 0)]
        flags = [misc(10, 0), misc(12), misc(11, 0), misc(11, difficulty=1)]
        self.assertEqual(eligible(rows, {10: 12}, flags, [effect(12, 53), effect(11, 89)]), {10})

    def test_inheritance_and_cant_crit(self):
        rows = [(i, {3}, 0, 0x08000000) for i in (1, 2, 3)]
        self.assertFalse(eligible(rows, {}, [misc(1, 0), misc(2, attr2=CANT_CRIT)], [effect(1), effect(2)]))

    def test_conversion_mismatch_requires_review(self):
        for row in [(10, {3}, CANT_CRIT, 0), (10, {89}, 0, 0)]:
            with self.assertRaises(ValueError):
                eligible([row], {}, [misc(10)], [effect(10)])


if __name__ == '__main__':
    unittest.main()
