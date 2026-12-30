"""Adds rows.json to a folder of 3.3.5 tables, in place.   python apply_rows.py <folder> [--check]

Existing rows must match except for the original Darkspear score labels. Any other
conflict stops the run before writing. Missing tables are named and skipped.
"""
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ETERNITY = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
sys.path[:0] = [os.path.join(ETERNITY, *p) for p in (('world', 'dungeons'), (), ('forevercore',))]
import dbc335
from dbcfile import Dbc


def same(a, b): return all(abs(a[k] - b[k]) <= 1e-4 * max(1, abs(a[k])) if isinstance(a[k], float) else a[k] == b[k] for k in a)


def score_label(row):
    # Use the resource limit sent by BattlegroundDSI, including in custom games.
    old = {91157: 'Bases: %2752w  Resources: %2749w/2000',
           91158: 'Bases: %2753w  Resources: %2750w/2000'}.get(row['ID'])
    if old and row['MapID'] == 2997 and row['String_lang'] == old:
        return dict(row, String_lang=old.replace('/2000', '/%1780w'))
    return row


def apply(folder, check=False):
    todo, clash, absent = {}, [], []
    for t, rows in json.load(open(os.path.join(HERE, 'rows.json'), encoding='utf-8')).items():
        p = os.path.join(folder, t + '.dbc')
        if not os.path.exists(p): absent.append(t); continue
        d = Dbc(p); assert d.fields == dbc335.width(t), (t, d.fields); by = d.by_id(); add = []
        bits = {r[3]: r[0] for r in d.rows} if t == 'AreaTable' else {}
        updated = 0
        for r in rows:
            if r['ID'] in by:
                cells = by[r['ID']]
                current = dbc335.to_dict(d, t, cells)
                expected = dbc335.to_dict(d, t, dbc335.from_dict(d, t, r))
                if same(expected, current): continue
                if t == 'WorldStateUI' and score_label(current) == expected:
                    # Change only the enUS string offset, keeping all other locales and flags.
                    cells[5] = d.add_string(expected['String_lang'])
                    updated += 1
                else: clash.append((t, r['ID']))
            elif bits.get(r.get('AreaBit')): clash.append((t, r['ID'], 'area bit %d belongs to %d' % (r['AreaBit'], bits[r['AreaBit']])))
            else: add.append(r)
        if add or updated: todo[t] = (p, d, add, len(d.rows), updated)
    if clash: raise SystemExit('already there and different, nothing written: %s' % clash)
    for t, (p, d, add, n, updated) in sorted(todo.items()):
        d.rows += [dbc335.from_dict(d, t, r) for r in add]
        if not check: d.save(p + '.new'); os.replace(p + '.new', p)
        print('%-22s %6d + %d, %d updated' % (t, n, len(add), updated))
    if absent: print('not in this folder:', absent)
    print('%d tables %s' % (len(todo), 'would change' if check else 'changed'))


if __name__ == '__main__': apply(sys.argv[1], '--check' in sys.argv)
