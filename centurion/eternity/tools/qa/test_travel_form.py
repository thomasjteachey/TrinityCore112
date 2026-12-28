"""Regression checks for the Travel Form rules. No DBC installation required."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from travel_form import exceptions, header, INDOORS, OUTDOORS


class TravelFormTest(unittest.TestCase):
    def test_flag_rooms_use_exterior_geometry(self):
        rooms = {(4295, 1, 25094): INDOORS, (4276, 1, 25095): INDOORS}
        forever = {(4295, 1, -1): 0, (4276, 1, -1): 0}
        rules = exceptions(rooms, forever)
        self.assertEqual(rules, dict.fromkeys(rooms, 'exterior'))
        for root, nameset, group in rooms:
            self.assertIn(f'case {root}: return exterior && nameSet == {nameset} && group == {group};',
                          header(rules))

    def test_no_change_in_adjacent_rooms_or_custom_buildings(self):
        local = {(4295, 1, 19343): INDOORS, (4295, 1, 19344): INDOORS,
                 (4295, 1, 19341): 0, (9999, 1, 19344): INDOORS}
        forever = {(4295, 1, -1): INDOORS, (4295, 1, 19343): INDOORS}
        self.assertEqual(exceptions(local, forever), {})

    def test_exact_group_takes_priority_over_root(self):
        local = {(208, 0, 3655): 0, (208, 0, 13209): INDOORS, (208, 0, 13210): OUTDOORS}
        forever = {(208, 0, -1): OUTDOORS, (208, 0, 13209): INDOORS}
        self.assertEqual(exceptions(local, forever), {(208, 0, 3655): 'true'})

    def test_explicit_outdoor_override_does_not_require_exterior_floor(self):
        key = (3973, 0, 18830)
        rules = exceptions({key: INDOORS}, {key: OUTDOORS})
        self.assertIn('case 3973: return nameSet == 0 && group == 18830;', header(rules))


if __name__ == '__main__':
    unittest.main()
