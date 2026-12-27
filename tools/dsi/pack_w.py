"""The new patch-W: the published one's files with ours over them.   python pack_w.py <published patch-W, unpacked> <client_pack.py's out folder> <out.MPQ>

Packing, checking and fetching is Eternity's world/pack.py; only the folder on the server is another. The published patch-W must be the
one the tables came from (chain.py reads the installed client): the unpacked copy of every table we replace is compared with it.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from apply_rows import ETERNITY
sys.path[:0] = [os.path.join(ETERNITY, 'art'), os.path.join(ETERNITY, 'world')]
import chain, pack
pack.HEAD = pack.HEAD.replace('$HOME/wow/tools/eternity-setup/world/pack/%s', '$HOME/dsi/pack/%s'); assert 'dsi/pack' in pack.HEAD


def main(old, new, out):
    c = chain.Chain(); have = {os.path.relpath(os.path.join(d, f), old).lower(): os.path.join(d, f) for d, _, fs in os.walk(old) for f in fs}; over = []
    for d, _, fs in os.walk(new):
        for f in fs:
            r = os.path.relpath(os.path.join(d, f), new)
            if r.lower() not in have: continue
            assert r.lower().startswith('dbfilesclient'), 'would replace ' + r
            if c.where(r) == 'patch-W.MPQ': assert open(have[r.lower()], 'rb').read() == c.read(r), 'the installed client has another ' + r
            over.append(f)
    print('replaces %d files of patch-W: %s' % (len(over), ', '.join(sorted(over))))
    pack.main(out, [old, new])


main(*sys.argv[1:4])
