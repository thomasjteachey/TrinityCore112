"""The client files as a folder to pack: land, art, tables, minimap index.   python client_pack.py <stage> <out folder>

Every table is the copy that wins in a Centurion client (chain.py), whichever archive it is in, with rows.json added. They all go into
patch-W, which is above every archive that has them.
"""
import os, shutil, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import apply_rows, json
import terrain_layers
from apply_rows import ETERNITY
sys.path.insert(0, os.path.join(ETERNITY, 'art'))
import chain
# md5translate.trs itself is in patch-X (1.4 GB); the client reads this one after it (MinimapFrame.cpp, LoadMD5Names)
TRS = 'textures\\Minimap\\md5translate_centurion.trs'


def main(stage, out):
    if os.path.isdir(out): shutil.rmtree(out)
    shutil.copytree(stage, out); c = chain.Chain(); order = [a[0] for a in c.arch]; W = order.index('patch-W.MPQ'); db = os.path.join(out, 'DBFilesClient'); os.makedirs(db)
    # Include the original layers in the shared package. Run terrain_layers.py
    # independently on the Eternity world stage, which has its own model paths.
    terrain_layers.main(os.path.join(out, 'World', 'Maps', '2997'))
    def over(path):
        w = c.where(path); assert w and order.index(w) <= W, '%s is won by %s, above patch-W' % (path, w); return w
    for t in json.load(open(os.path.join(HERE, 'rows.json'), encoding='utf-8')):
        p = 'DBFilesClient\\%s.dbc' % t; w = over(p); open(os.path.join(db, t + '.dbc'), 'wb').write(c.read(p)); print('%-22s from %s' % (t, w))
    apply_rows.apply(db)
    have = {os.path.splitext(f)[0][len('eternity_2997_'):] for f in os.listdir(os.path.join(stage, 'textures', 'Minimap')) if f.startswith('eternity_2997_')}
    assert len(have) == 25, len(have)
    # the client drops a last line without a line end after it, so the file ends with one nobody asks for
    lines = ['dir: 2997'] + ['2997\\map%s.blp\teternity_2997_%s.blp' % (k, k) for k in sorted(have)] + ['2997\\end.blp\tend.blp', '']
    open(os.path.join(out, TRS), 'wb').write('\r\n'.join(lines).encode('ascii')); print('minimap index: %d tiles' % len(have))


main(*sys.argv[1:3])
