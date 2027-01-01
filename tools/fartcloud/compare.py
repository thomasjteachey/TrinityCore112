"""compare.py <old Spell.dbc> <new Spell.dbc>    nothing but Crop Dusted may have been added, and nothing changed"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC                                          # noqa: E402

old, new = DBC(sys.argv[1]), DBC(sys.argv[2])
assert new.recs[:old.n] == old.recs and bytes(new.strings[:len(old.strings)]) == bytes(old.strings), 'an old row changed'
added = new.recs[old.n:]
assert [new.u(r, 0) for r in added] == [94480], 'added: %s' % [new.u(r, 0) for r in added]
print('%d rows as before, and %s: %s' % (old.n, new.s(new.u(added[0], 136)), new.s(new.u(added[0], 187))))
