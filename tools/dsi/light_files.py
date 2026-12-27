"""The battleground's light in the client's two text files, which Mados reads instead of the tables.   python light_files.py <forever_data> <light_lines_2997.txt> <out folder>

They ship in runtime.zip's forever_data. The lines are Eternity's (world/dungeons/lights); no line for a light or setting already there is added.
"""
import os, sys


def key(l): p = l.split(); return tuple(p[:3]) if p[0] in 'IFRB' else tuple(p[:2])


def main(src, lines, out):
    add, f = {}, None
    for l in open(lines, encoding='latin-1').read().splitlines():
        if l.startswith('##'): f = l.split()[-1]; add[f] = []
        elif l: add[f].append(l)
    assert set(add) == {'ar_world_light.txt', 'hd_forever_light.txt'}; os.makedirs(out, exist_ok=True)
    for f, new in add.items():
        b = open(os.path.join(src, f), 'rb').read().decode('latin-1'); nl = '\r\n' if b.rstrip('\n').endswith('\r') or b.count('\r\n') * 2 > b.count('\n') else '\n'
        old = [l for l in b.splitlines() if l and l[0] not in '#V']; seen = {key(l) for l in old}; twice = [l for l in new if key(l) in seen]
        assert not twice, (f, twice[:3])
        if f.startswith('ar_'):
            skies = {l.split()[1] for l in old if l[0] == 'S'} | {'0'}; assert all(l.split()[3] in skies for l in new if l[0] == 'P'), 'a sky without a line'
        open(os.path.join(out, f), 'wb').write((b.rstrip('\r\n') + nl + '# Darkspear Islands (map 2997)' + nl + nl.join(new) + nl).encode('latin-1')); print(f, '+', len(new))


main(*sys.argv[1:4])
