"""Replay Eternity's migration twice in memory and compare with Forever's effective spell groups.

See server/eternity_aura_stacking_checks.md for the snapshot format. Uses the trusted
local ForeverCore checkout and unpacked DB2 index. Never writes to either database.
"""
import argparse
from collections import defaultdict
from itertools import combinations_with_replacement
from pathlib import Path
import pickle
import re
import sqlite3
import struct
import subprocess


REV = '54d0dfb7a99b44263cabdc0dd9c919d19d4e10b6'
UPDATES = (
    'updates/world/master/2026_10_26_55_world_classic_aura_exclusivity',
    'custom/world/2026_11_02_02_world_camp_buffs_exclusive',
    'custom/world/2026_11_13_81_world_forever_well_fed_exclusive',
    'custom/world/2026_11_28_20_world_forever_consumable_stacking',
    'custom/world/2026_12_08_30_world_classic_one_judgement_of_light_and_wisdom',
)
MIGRATION = Path(__file__).resolve().parents[2] / 'server/eternity_aura_stacking.sql'


def database():
    db = sqlite3.connect(':memory:')
    db.executescript("""
        CREATE TABLE spell_group (id INTEGER, spell_id INTEGER, PRIMARY KEY (id, spell_id));
        CREATE TABLE spell_group_stack_rules (group_id INTEGER PRIMARY KEY, stack_rule INTEGER);
    """)
    return db


def reference(root):
    db = database()
    for table in ('spell_group', 'spell_group_stack_rules'):
        dump = (root / 'db/world_tables' / (table + '.sql')).read_text(encoding='utf-8')
        for insert in re.findall(r'INSERT INTO [^;]+;', dump):
            db.executescript(insert)
    db.execute("CREATE TABLE spell_script_names (spell_id INTEGER, ScriptName TEXT)")
    for update in UPDATES:
        sql = subprocess.check_output(['git', '-C', str(root / 'src'), 'show', f'{REV}:sql/{update}.sql'])
        db.executescript(sql.decode('utf-8'))
    return db


def snapshot(db):
    return (set(db.execute('SELECT id, spell_id FROM spell_group')),
            dict(db.execute('SELECT group_id, stack_rule FROM spell_group_stack_rules')))


def resolve(state, first, shared):
    """Expand subgroups, omitting parent rules when both spells share a child."""
    rows, rules = state
    members, children = defaultdict(set), defaultdict(set)
    for group, spell in rows:
        if spell < 0:
            children[group].add(-spell)
        elif first(spell) in shared:
            members[group].add(first(spell))

    def expand(group):
        for child in children[group]:
            members[group].update(expand(child))
        return members[group]

    pairs = {}
    same_effect = set()
    for group, rule in sorted(rules.items()):
        spells = sorted(expand(group))
        if rule == 3 and spells:
            same_effect.add(tuple(spells))
        for a, b in combinations_with_replacement(spells, 2):
            if any({a, b} <= members[child] for child in children[group]):
                continue
            pairs.setdefault((a, b), rule)
    # One-caster rules do not prohibit a second caster. Group 2900 implements
    # Forever's per-warlock Bane category and is verified separately.
    return {pair: rule for pair, rule in pairs.items() if rule != 2}, same_effect


def dbc(path, fields):
    data = path.read_bytes()
    magic, count, width, size, strings = struct.unpack_from('<4s4I', data)
    assert (magic, width, size, len(data)) == (b'WDBC', fields, fields * 4, 20 + count * size + strings)
    return struct.iter_unpack(f'<{fields}I', data[20:20 + count * size])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshot', type=Path)
    parser.add_argument('forever', type=Path)
    parser.add_argument('index', type=Path)
    args = parser.parse_args()

    def rows(file):
        for line in (args.snapshot / file).read_text(encoding='utf-8-sig').splitlines():
            yield tuple(map(int, line.split()))

    spells = {r[0]: r for r in dbc(args.snapshot / 'Spell.dbc', 234)}
    # LoadSpellRanks starts with talents and rejects incomplete SQL chains.
    ranks = {}
    for row in dbc(args.snapshot / 'Talent.dbc', 23):
        if row[5] in spells and row[4] in spells:
            ranks.update((s, row[4]) for s in row[4:9] if s in spells)
    chains = defaultdict(list)
    for root, spell, rank in rows('ranks.tsv'):
        chains[root].append((rank, spell))
    for root, chain in chains.items():
        if root in spells and len(chain) > 1 and all(
                rank == n and spell in spells for n, (rank, spell) in enumerate(sorted(chain), 1)):
            ranks.update((spell, root) for _, spell in chain)

    def first(spell):
        return ranks.get(spell, spell)

    # The council encounter deliberately links each member to the other three.
    misc = pickle.loads((args.index / 'SpellMisc.pkl').read_bytes())
    flags = {r['SpellID']: r['Attributes'][3] for r in misc.values() if not r['DifficultyID']}
    auras = {s for s in spells.keys() & flags.keys() if any(spells[s][95:98])}
    separate = {s for s in auras if (spells[s][7] ^ flags[s]) & 0x80}
    assert separate == {1289122} and spells[1289122][7] & 0x80, separate

    expected = snapshot(reference(args.forever))
    names = pickle.loads((args.index / 'SpellName.pkl').read_bytes())
    ids = {row['ID'] for row in names.values()} | {spell for _, spell in expected[0]}
    shared = {first(spell) for spell in spells.keys() & ids}
    want, same = resolve(expected, first, shared)
    db = database()
    db.executemany('INSERT INTO spell_group VALUES (?,?)', rows('groups'))
    db.executemany('INSERT INTO spell_group_stack_rules VALUES (?,?)', rows('rules'))
    baseline = snapshot(db)
    before, _ = resolve(baseline, first, shared)
    sql = MIGRATION.read_text(encoding='utf-8').replace('USE eternityworld;', '').replace('START TRANSACTION;', 'BEGIN;')
    db.executescript(sql)
    after = snapshot(db)
    db.executescript(sql)
    assert snapshot(db) == after, 'migration changed on second run'
    for group, spell in after[0] - baseline[0]:
        assert spell in spells and spell == first(spell), (group, spell, 'invalid first rank')
    for group, spell in expected[0]:
        if spell in spells:
            assert (group, first(spell)) in after[0], (group, spell, 'missing member')
    got, same_after = resolve(after, first, shared)
    changes = sum(before.get(p) != want.get(p) for p in before.keys() | want.keys())
    differences = [(p, want.get(p), got.get(p)) for p in sorted(got.keys() | want.keys()) if got.get(p) != want.get(p)]
    assert not differences, (len(differences), differences[:12])
    assert same_after == same, 'different same-effect groups'
    assert after[1][2900] == 2 and {s for g, s in after[0] if g == 2900} == {603, 980, 1225228}
    assert 1010 not in after[1], 'legacy per-caster group shadows blessing rules'

    # Only direct, single-target periodic effects in this regression set.
    # The group check is earlier than the different-caster flag in both cores.
    for root, count, aura in ((139, 10, 8), (774, 11, 8), (8936, 9, 8), (8070, 1, 8), (3034, 3, 64), (16143, 1, 3)):
        chain = [s for s in spells if first(s) == root]
        assert len(chain) == count, (root, chain)
        assert (root, root) not in got
        for spell in chain:
            row = spells[spell]
            slot = row[95:98].index(aura)
            assert row[49] <= 1 and row[71 + slot] == 6, spell
            assert row[86 + slot] in (6, 21, 25) and not row[89 + slot], spell
    print(f'{len(spells)} spells, {len(shared)} shared roots, {changes} differing group decisions before, '
          f'{len(differences)} after. Six periodic families and repeat application passed.')


if __name__ == '__main__':
    main()
