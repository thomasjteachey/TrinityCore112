"""Do the packs of a client folder fit together, as far as looks go? Takes seconds and needs no game.

  python check_looks.py <client or profile folder>        exit code 1 when a face or a pack's own model is wrong

1. FACES. Every playable race: the head's mesh (CreatureDisplayInfo -> CreatureModelData) and its skin (CharSections) come from tables in
   different archives. An HD skin on the original mesh, or the other way round, puts eyes and mouth in the wrong place. That happens when
   an archive above the model profile brings creature tables of its own (2026-12-31: a test pack with patch-W's tables, an orc with a crooked face).
2. MISSING LOOKS. The profiles in CenturionOptions\\ModelProfiles replace patch-W's creature tables. What is only in patch-W does not exist there.
3. NAMES. The client keeps loaded models by file name without the folder, so a pack's own model must not be called like one the game has."""
import os, re, struct, sys
sys.path.insert(0, r'C:\Projects\Gamedev\wow\tools\mpqpy')
from mpqread import MPQ

PROFILES = (('patch-F.MPQ', {'hd-creatures'}, set()), ('patch-V.MPQ', {'hd-players'}, set()),                       # as in CenturionGraphicsPacks.cpp
            ('stock.MPQ', set(), {'hd-creatures', 'hd-players'}), ('original.MPQ', {'hd-creatures'}, {'hd-players'}), ('all.MPQ', {'hd-players'}, set()),
            ('players.MPQ', {'hd-players'}, {'hd-creatures'}))
OPTIONAL = {'patch-f.mpq', 'patch-g.mpq', 'patch-h.mpq', 'patch-j.mpq', 'patch-k.mpq', 'patch-t.mpq', 'patch-u.mpq', 'patch-v.mpq', 'patch-y.mpq', 'patch-z.mpq', 'patch-l.mpq', 'patch-{.mpq'}


class Table:
    def __init__(self, data):
        n, self.fields, size, _ = struct.unpack_from('<4I', data, 4)
        self.rows = {r[0]: r for r in struct.iter_unpack('<%dI' % (size // 4), data[20:20 + n * size])}; self.text = data[20 + n * size:]

    def s(self, at): return self.text[at:self.text.index(0, at)].decode('latin1').lower() if at else ''


def rank(name):
    m = re.match(r'patch(?:-enus)?-(.)\.mpq$', name.lower())
    return (2, ord(m[1])) if m else (1, 0) if name.lower().startswith('patch') else (0, 0)


def mounted(client):
    """(name, archive) from the weakest to the strongest, for the graphics packs that are switched on"""
    options = os.path.join(client, 'CenturionOptions'); chosen = os.path.join(options, 'ActiveTestPacks.txt')
    on = set(re.findall(r'[\w-]+', open(chosen).read())) if os.path.exists(chosen) else set()
    paths = [(rank(f), 0, os.path.join(d, f)) for d in (os.path.join(client, 'Data'), os.path.join(client, 'Data', 'enUS')) for f in os.listdir(d)
             if f.lower().endswith('.mpq') and f.lower() not in OPTIONAL and 'speech' not in f.lower()]
    for i, (name, needs, hates) in enumerate(PROFILES):
        if needs <= on and not hates & on:
            places = [os.path.join(options, 'ModelProfiles', name)] if not name.startswith('patch') else [os.path.join(client, 'Data', name), os.path.join(options, 'DisabledGraphics', 'Data', name)]
            path = next((p for p in places if os.path.exists(p)), None)
            if path: paths.append((rank(name) if name.startswith('patch') else (2, ord('z')), i + 1, path))
    return on, [(os.path.basename(p), MPQ(p)) for _, _, p in sorted(paths)]


def main(client):
    on, archives = mounted(client); bad = []
    where = lambda file: [(n, a) for n, a in archives if a.find(file) is not None]
    tables, origin = {}, {}
    for t in ('CreatureDisplayInfo', 'CreatureModelData', 'CharSections', 'ChrRaces'):
        name, archive = where('DBFilesClient\\%s.dbc' % t)[-1]; tables[t], origin[t] = Table(archive.extract('DBFilesClient\\%s.dbc' % t)), name
    looks, models, skins, races = tables.values()
    print('packs: %s; tables from %s' % (', '.join(sorted(on)) or 'none', ', '.join('%s: %s' % x for x in origin.items())))

    seen = 0
    for race in (1, 2, 3, 4, 5, 6, 7, 8, 10, 11):
        for sex in (0, 1):
            look = looks.rows.get(races.rows[race][4 + sex]); mesh = models.s(models.rows[look[1]][2]) if look and look[1] in models.rows else 'no model'
            skin = next((skins.s(r[4]) for r in skins.rows.values() if r[1:4] == (race, sex, 0) and r[4]), 'no skin')
            seen += 1
            if ('\\hd\\' in mesh) != ('\\hd\\' in skin): bad.append('FACE race %d sex %d: mesh %s, skin %s' % (race, sex, mesh, skin))
    print('faces: %d heads looked at' % seen)

    patch_w = next((a for n, a in archives if n.lower() == 'patch-w.mpq'), None); warned = []
    if patch_w and origin['CreatureDisplayInfo'] != 'patch-W.MPQ':
        lost = sorted(set(Table(patch_w.extract('DBFilesClient\\CreatureDisplayInfo.dbc')).rows) - set(looks.rows))
        if lost: warned.append('WARNING %d look(s) of patch-W do not exist in %s: %s' % (len(lost), origin['CreatureDisplayInfo'], lost[:12]))

    paths = {os.path.splitext(models.s(r[2]))[0] for r in models.rows.values()}; known = {}
    for path in paths: known.setdefault(path.split('\\')[-1], set()).add(path)
    for name, archive in archives:
        if not name.startswith('patch-}'): continue
        own = [path for path in paths if '\\hd\\' not in path and archive.find(path + '.m2') is not None]
        for path in own:
            others = {o for o in known[path.split('\\')[-1]] if '\\hd\\' not in o} - {path}
            if others: bad.append('NAME %s is called like %s' % (path, ', '.join(sorted(others))))
        print('names: %d models of its own in %s' % (len(own), name))
    for line in warned + bad: print(line)
    print('LOOKS FAIL' if bad else 'LOOKS ok')
    return bool(bad)


if __name__ == '__main__': sys.exit(main(sys.argv[1]))
