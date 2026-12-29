"""Run on the Eternity host against the extracted client and staged files."""
from itertools import product
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from one_time_pvp_gear import outfit
from stage_pvp_sets import REALM, PAIRS, SET_SLOTS, Table, catalog, migration, pair_sets, query


class PvPTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = REALM / "data/dbc"
        cls.sets = Table((cls.source / "ItemSet.dbc").read_bytes(), 53)
        cls.members = pair_sets(cls.sets)
        cls.pieces = catalog(cls.members)
        # Inspect actual post-migration template and stock rows on the shadow tables.
        sql = migration(cls.pieces, True).replace("SELECT COUNT(*) AS checks_passed FROM checks;", "")
        rows = query(sql + """
            SELECT i.entry,i.itemset,i.InventoryType,v.entry,v.ExtendedCost
            FROM offers o JOIN test_item_template i ON i.entry=o.item
            JOIN test_npc_vendor v ON v.entry=o.npc AND v.item=i.entry;
        """)
        cls.actual = {entry: rest for entry, *rest in rows}

    def test_all_mixes(self):
        self.assertEqual(len(self.actual), 720)
        for a, h in PAIRS:
            options = {slot: [] for slot in SET_SLOTS.values()}
            for p in self.pieces:
                if p.original in (a, h):
                    for item in (p.world, p.twin):
                        _, kind, _, _ = self.actual[item]
                        options[SET_SLOTS[kind]].append(item)
            self.assertEqual({len(ids) for ids in options.values()}, {4})
            # Two factions times two vendor modes for each of six slots.
            for gear in product(*options.values()):
                self.assertEqual({self.actual[e][0] for e in gear}, {a})

    def test_rogue(self):
        worn = [995665, 995666, 995667, 995668, 995669, 995592]
        self.assertEqual([self.actual[e][0] for e in worn], [394] * 6)
        r = self.sets.rows[394]
        self.assertIn((6, 14049), zip(r[43:51], r[35:43]))
        guards = next(p for p in self.pieces if p.world == 272755)
        self.assertEqual(self.actual[guards.world], [394, 8, 921128, 3008])
        self.assertEqual(self.actual[guards.twin], [394, 8, 920128, 3])
        self.assertEqual(self.actual[995592], self.actual[guards.twin])

    def test_outfit_keeps_horde_look(self):
        pieces = [p for p in self.pieces if p.original == 393]
        sets = {393: [p.world for p in pieces]}
        for group in (393, 394):
            items = {p.world: (p.kind, group, 4, 60, 8, -1, 100, 0) for p in pieces}
            sid, _, gear = outfit(4, 0, 2, 60, True, {}, {10: 50}, sets, items, True)
            self.assertEqual(sid, group)
            self.assertEqual(set(gear.values()), set(sets[393]))

    def test_staged_tables(self):
        for source, output in ((self.source, stage / "server"), (client, stage / "client/DBFilesClient")):
            old = Table((source / "Item.dbc").read_bytes(), 8)
            new = Table((output / "Item.dbc").read_bytes(), 8)
            self.assertEqual(new.rows.keys() - old.rows.keys(), {p.twin for p in self.pieces if p.fresh})
            self.assertTrue(old.rows.items() <= new.rows.items())
            self.assertEqual(old.strings, new.strings)
            for p in self.pieces:
                self.assertEqual(new.rows[p.twin][1:], old.rows[p.world][1:])
            old = Table((source / "ItemSet.dbc").read_bytes(), 53)
            data = (output / "ItemSet.dbc").read_bytes()
            new = Table(data, 53)
            self.assertEqual(old.rows.keys(), new.rows.keys())
            for sid, row in old.rows.items():
                self.assertEqual(row[2:], new.rows[sid][2:])
                if sid not in {a for a, h in PAIRS}:
                    self.assertEqual(old.title(sid), new.title(sid))
            self.assertEqual(pair_sets(new), self.members)
            self.assertEqual(new.encode(), data)

    def test_reject_bonus_drift(self):
        bad = Table(self.sets.encode(), 53)
        r = bad.rows[393]
        bad.rows[393] = (*r[:35], 0, *r[36:])
        with self.assertRaisesRegex(ValueError, "Different bonuses"):
            pair_sets(bad)


if __name__ == "__main__":
    client, stage = map(Path, sys.argv[1:3])
    unittest.main(argv=[sys.argv[0]])
