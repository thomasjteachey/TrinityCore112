"""Stage Random Mount (200032) data. No database, archive or install is modified."""
import argparse
import csv
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'blood_beneath_arena'))
from dbcrow import DBC

TABLES = {'Spell': 234, 'SkillLineAbility': 14, 'Item': 8,
          'CreatureDisplayInfo': 16, 'CreatureModelData': 28}
# Model profiles can replace both creature tables after the locale packs load.
CLIENT = ('patch-enUS-A', 'patch-enUS-B', 'patch-W', 'patch-F', 'patch-enUS-K',
          'all', 'players', 'stock', 'eternity')
ART = r'Creature\MountBox'


@dataclass(frozen=True)
class Mount:
    entry: int
    mount: int
    source_spell: int
    name: str
    model: int
    texture1: int
    texture2: int
    scale: float
    alpha: int
    width: float
    height: float
    mount_height: float
    item_display: int
    spell_icon: int


def catalog():
    with (HERE / 'mounts.csv').open(encoding='utf-8', newline='') as f:
        mounts = [Mount(**{k: Mount.__annotations__[k](v) for k, v in row.items()})
                  for row in csv.DictReader(f)]
    for keys in [('entry',), ('mount',), ('source_spell',), ('model', 'texture1', 'texture2')]:
        if len({tuple(getattr(m, k) for k in keys) for m in mounts}) != len(mounts):
            raise ValueError(f'Duplicate {keys}')
    return mounts


def patch(src, dst, table, mounts):
    db = DBC(str(src))
    if db.f != TABLES[table]:
        raise ValueError(f'Unexpected layout in {src}')
    rows = dict(zip(db.ids(), db.recs))
    models = {}
    for m in mounts:
        model = models.setdefault(m.model, m.entry)
        i = m.entry
        if table == 'Spell':
            # White Polar Bear has only Mounted and Increase Mounted Speed (+100%).
            base, ints, floats = 54753, {110: i, 133: m.spell_icon}, {}
            strings = {136: m.name, 170: 'Summons or dismisses your ' + m.name + '. This is a very fast mount.',
                       187: 'Increases speed by $s2%.'}
            if [db.u(rows[base], j) for j in (71, 72, 81, 95, 96)] != [6, 6, 99, 78, 32]:
                raise ValueError(f'Unexpected mount spell in {src}')
        elif table == 'SkillLineAbility':
            base, ints, floats, strings = 19141, {2: i}, {}, {}
            if db.u(rows[base], 1) != 777 or db.u(rows[base], 2) != 54753:
                raise ValueError(f'Unexpected riding skill in {src}')
        elif table == 'Item':
            base, ints, floats, strings = 202415, {5: m.item_display}, {}, {}
        elif table == 'CreatureDisplayInfo':
            base, ints, floats = 28428, {1: model, 5: m.alpha}, {4: m.scale}
            strings = {6: str(m.texture1), 7: str(m.texture2 or ''), 8: '', 9: ''}
        else:
            if model != i:
                continue
            base, ints = 2897, {13: 0}
            floats = {4: 1.0, 14: m.width, 15: m.height, 16: m.mount_height}
            strings = {2: rf'{ART}\{m.model}.mdx'}

        # Compare string values instead of offsets. Never replace another feature's row.
        row = bytearray(rows[base])
        struct.pack_into('<I', row, 0, i)
        for field, value in ints.items():
            struct.pack_into('<I', row, 4 * field, value)
        for field, value in floats.items():
            struct.pack_into('<f', row, 4 * field, value)
        old = rows.get(i)
        for field, value in strings.items():
            offset = db.u(old, field) if old is not None else db.add_string(value)
            if db.s(offset) != value:
                raise ValueError(f'Conflicting {src} row {i} field {field}')
            struct.pack_into('<I', row, 4 * field, offset)
        if old is None:
            db.recs.append(row)
            db.n += 1
        elif row != old:
            raise ValueError(f'Conflicting {src} row {i}')
    dst.parent.mkdir(parents=True, exist_ok=True)
    db.save(str(dst))


def stage(root, out):
    mounts = catalog()
    if root.resolve() == out.resolve():
        raise ValueError('Use a separate output directory')
    for name in ['centurion', 'eternity', *('client/' + pack for pack in CLIENT)]:
        source = root / name
        tables = set(TABLES)
        if name.startswith('client/') and name not in ('client/eternity', 'client/patch-enUS-A'):
            tables = {'CreatureDisplayInfo', 'CreatureModelData'}
            if name in ('client/patch-enUS-B', 'client/patch-W'):
                tables.add('Spell')
        for table in sorted(tables):
            path = Path(name) / (table + '.dbc')
            patch(root / path, out / path, table, mounts)
        for table, field in [('ItemDisplayInfo', 'item_display'), ('SpellIcon', 'spell_icon')]:
            path = source / (table + '.dbc')
            if path.exists():
                missing = {getattr(m, field) for m in mounts} - set(DBC(str(path)).ids())
                if missing:
                    raise ValueError(f'{path} missing {missing}')

    # Same numeric filenames used by the Eternity art pipeline. Only the shared
    # pack needs the assets, including when the realm supplies its own DBCs.
    refs = {rf'{ART}\{m.model}.m2' for m in mounts}
    refs.update(rf'{ART}\{t}.blp' for m in mounts for t in (m.texture1, m.texture2) if t)
    (out / 'art.txt').write_text('\n'.join(sorted(refs)) + '\n', encoding='ascii')
    values = ',\n'.join("(%d, '%s', %d)" % (m.entry, m.name.replace("'", "''"), m.item_display)
                         for m in mounts)
    sql = (HERE / 'world.sql.in').read_text(encoding='utf-8').replace('@MOUNTS@', values)
    (out / 'world.sql').write_text(sql, encoding='utf-8')
    print(f'{len(mounts)} mount rewards, {len(refs)} model and texture references')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    stage(args.root, args.out)
