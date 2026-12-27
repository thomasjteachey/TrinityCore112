"""Adds rows.json to a folder of 3.3.5 tables, in place.   python apply_rows.py <folder> [--check]

Every table keeps its own lineage: rows are only added, a row that is there already must be the same, and one that differs stops the run before
anything is written. Running it twice changes nothing. Tables that are not in the folder are named and skipped.
"""
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ETERNITY = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
sys.path[:0] = [os.path.join(ETERNITY, *p) for p in (('world', 'dungeons'), (), ('forevercore',))]
import dbc335
from dbcfile import Dbc


def same(a, b): return all(abs(a[k] - b[k]) <= 1e-4 * max(1, abs(a[k])) if isinstance(a[k], float) else a[k] == b[k] for k in a)


def apply(folder, check=False):
    todo, clash, absent = {}, [], []
    for t, rows in json.load(open(os.path.join(HERE, 'rows.json'), encoding='utf-8')).items():
        p = os.path.join(folder, t + '.dbc')
        if not os.path.exists(p): absent.append(t); continue
        d = Dbc(p); assert d.fields == dbc335.width(t), (t, d.fields); by = d.by_id(); add = []
        bits = {r[3]: r[0] for r in d.rows} if t == 'AreaTable' else {}
        for r in rows:
            if r['ID'] in by:
                if not same(dbc335.to_dict(d, t, dbc335.from_dict(d, t, r)), dbc335.to_dict(d, t, by[r['ID']])): clash.append((t, r['ID']))
            elif bits.get(r.get('AreaBit')): clash.append((t, r['ID'], 'area bit %d belongs to %d' % (r['AreaBit'], bits[r['AreaBit']])))
            else: add.append(r)
        if add: todo[t] = (p, d, add, len(d.rows))
    if clash: raise SystemExit('already there and different, nothing written: %s' % clash)
    for t, (p, d, add, n) in sorted(todo.items()):
        d.rows += [dbc335.from_dict(d, t, r) for r in add]
        if not check: d.save(p + '.new'); os.replace(p + '.new', p)
        print('%-22s %6d + %d' % (t, n, len(add)))
    if absent: print('not in this folder:', absent)
    print('%d tables %s' % (len(todo), 'would change' if check else 'changed'))


if __name__ == '__main__': apply(sys.argv[1], '--check' in sys.argv)
