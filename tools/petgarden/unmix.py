"""The live tables without the garden's rows, for build_pets.py: a realm that has the garden already holds them, and others have changed the tables since.

  python unmix.py --live DIR --before DIR --ours DIR --out DIR

--live    what `remake.sh dump` fetched: client/<pack>/*.dbc, server/*.dbc
--before  base/ and server/, the tables without the garden that --ours was made from: remake.sh keeps them as from/ beside it. With older ones,
          rows others added in between would be taken for the garden's and go (12-31: 21 spells of the new gear; compare.py said so)
--ours    build_pets.py's --out that is the one on the realm now
--out     gets base/ and server/, the same two folders as things are today, and server/live.md5: the realm's tables as they are

A row the garden added goes; one it changed goes back to what it was, unless somebody has changed it again since (that is said, and kept).
Spell.dbc: rows that are only in patch-enUS-A are taken along, for the client reads patch-W's table and never sees those.
"""
import argparse, hashlib, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools'), 'forevercore'))
from dbcfile import Dbc                                                            # noqa: E402

W = ('Spell', 'SpellIcon', 'CreatureDisplayInfo', 'CreatureModelData', 'Map', 'AreaTable', 'MapDifficulty', 'Light')
A = ('SkillLineAbility', 'Item', 'ItemDisplayInfo')
TEXT = {'Spell': [k for k in range(136, 204) if (k - 136) % 17 < 16], 'SpellIcon': (1,), 'CreatureDisplayInfo': (6, 7, 8, 9), 'CreatureModelData': (2,), 'ItemDisplayInfo': (1, 2, 3, 4, 5, 6)}


def plain(t, name, row):
    """a row with its words in place of their places"""
    return [t.s(v) if k in TEXT.get(name, ()) and v < len(t.strings) else v for k, v in enumerate(row)]


def unmix(name, live, before, ours, out):
    now, was, made = Dbc(live), Dbc(before), Dbc(ours)
    if open(live, 'rb').read() == open(ours, 'rb').read(): shutil.copyfile(before, out); return '%s: as we left it' % name
    old, own = was.by_id(), made.by_id(); rows, gone, back, kept = [], 0, 0, []
    for r in now.rows:
        i = r[0]
        if i in own and i not in old: gone += 1; continue
        if i in own and own[i] != old[i] and plain(made, name, own[i]) != plain(was, name, old[i]):
            if plain(now, name, r) == plain(made, name, own[i]):
                back += 1; r = list(old[i])
                for k in TEXT.get(name, ()):
                    if r[k]: r[k] = now.add_string(was.s(r[k]))
            else: kept.append(i)
        rows.append(r)
    here = {r[0] for r in now.rows}; lost = [i for i in own if i not in here]
    new = [r[0] for r in rows if r[0] not in old]
    changed = [r[0] for r in rows if r[0] in old and plain(now, name, r) != plain(was, name, old[r[0]])]
    now.rows = rows; now.save(out)
    return '%s: %d of ours out, %d as before; by others: %d new %s, %d changed %s, %d gone %s%s' % (
        name, gone, back, len(new), new[:20], len(changed), changed[:10], len(lost), lost[:10], ', CHANGED AGAIN, look at them: %s' % kept if kept else '')


def main():
    p = argparse.ArgumentParser()
    for n in ('live', 'before', 'ours', 'out'): p.add_argument('--' + n, required=True)
    a = p.parse_args(); J = os.path.join
    shutil.rmtree(a.out, ignore_errors=True); shutil.copytree(J(a.before, 'base'), J(a.out, 'base')); shutil.copytree(J(a.before, 'server'), J(a.out, 'server'))
    for pack, part, names in (('patch-W', 'client-W', W), ('patch-enUS-A', 'client-A', A)):
        for n in names: print('client', unmix(n, J(a.live, 'client', pack, n + '.dbc'), J(a.before, 'base', n + '.dbc'), J(a.ours, part, 'DBFilesClient', n + '.dbc'), J(a.out, 'base', n + '.dbc')))
    for pack in ('all', 'players', 'stock'):
        for n in ('CreatureDisplayInfo', 'CreatureModelData'):
            print(pack, unmix(n, J(a.live, 'client', pack, n + '.dbc'), J(a.before, 'base', pack, n + '.dbc'), J(a.ours, 'client-' + pack, 'DBFilesClient', n + '.dbc'), J(a.out, 'base', pack, n + '.dbc')))
    sums = []
    for f in sorted(os.listdir(J(a.live, 'server'))):
        n = f[:-4]; print('realm ', unmix(n, J(a.live, 'server', f), J(a.before, 'server', f), J(a.ours, 'server-dbc', f), J(a.out, 'server', f)))
        sums.append('%s  %s\n' % (hashlib.md5(open(J(a.live, 'server', f), 'rb').read()).hexdigest(), f))
    with open(J(a.out, 'server', 'live.md5'), 'w', newline='\n') as f: f.write(''.join(sums))
    spell, under = Dbc(J(a.out, 'base', 'Spell.dbc')), Dbc(J(a.live, 'client', 'patch-enUS-A', 'Spell.dbc')); have, realm = spell.by_id(), Dbc(J(a.live, 'server', 'Spell.dbc')).by_id(); took = []
    for r in under.rows:
        if r[0] in have or r[0] not in realm: continue
        r = list(r)
        for k in TEXT['Spell']:
            if r[k]: r[k] = spell.add_string(under.s(r[k]))
        spell.rows.append(r); took.append(r[0])
    spell.save(J(a.out, 'base', 'Spell.dbc')); print('client Spell: taken along from patch-enUS-A: %s' % took)


main()
