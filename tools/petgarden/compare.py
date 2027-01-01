"""python compare.py <live> <out>   what build_pets.py's tables would change against the live ones (`dump`'s folder): new, changed and lost rows"""
import os, sys
sys.path.insert(0, os.path.join(os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools'), 'forevercore'))
from dbcfile import Dbc                                                            # noqa: E402
live, out = sys.argv[1:3]; bad = 0
for a, b in [('client/patch-W', 'client-W/DBFilesClient'), ('client/patch-enUS-A', 'client-A/DBFilesClient'), ('server', 'server-dbc')] + [('client/' + p, 'client-%s/DBFilesClient' % p) for p in ('all', 'players', 'stock')]:
    for f in sorted(os.listdir(os.path.join(out, b))):
        t, u = Dbc(os.path.join(live, a, f)), Dbc(os.path.join(out, b, f)); old, new = t.by_id(), u.by_id()
        words = {k for k in range(t.fields) if f == 'Spell.dbc' and 136 <= k < 204}
        if f in ('SpellIcon.dbc', 'CreatureDisplayInfo.dbc', 'CreatureModelData.dbc', 'ItemDisplayInfo.dbc', 'Map.dbc', 'AreaTable.dbc', 'MapDifficulty.dbc'): words = set(range(1, t.fields))
        text = lambda x, v: x.s(v) if v < len(x.strings) and (v == 0 or x.strings[v - 1] == 0) else v
        lost = sorted(set(old) - set(new)); add = sorted(set(new) - set(old))
        diff = [i for i in old if i in new and old[i] != new[i] and any(x != y and not (k in words and text(t, x) == text(u, y)) for k, (x, y) in enumerate(zip(old[i], new[i])))]
        bad += len(lost); print('%-20s %-25s %5d new %-34s %4d changed %-30s %d LOST %s' % (a[-19:], f, len(add), '%s-%s' % (add[0], add[-1]) if add else '', len(diff), diff[:4] or '', len(lost), lost[:6] or ''))
print('LOST ROWS: %d' % bad if bad else 'nothing is lost')
