"""Server map data of map 2997 for Centurion, out of a tree that has Eternity's (runs on the server).

  python3 server_data.py <data folder with 2997> <Centurion's data folder> <out folder>

The land is the same on both realms, and so are heights (maps), pathing (mmaps) and what stands where (vmaps). Seven buildings have a
name of their own in Centurion's client (stage_land.py), since a building of that name is already there with another shape: their collision
files get the same names here. Nothing goes over a file Centurion has.
"""
import os, re, shutil, struct, sys
OWN = {'wallpiece03', 'magetower', 'pirateship_plank', 'troll_hotel01', 'trollhut_desert', 'trollshoppingmall01', 'elvendestroyerwreckback'}
FIXED = struct.Struct('<IHI3f3ff')


def rename(name):
    stem = name.split('.')[0]
    return '_' + name[1:] if stem.lower() in OWN else name


def file(name):
    """A few names end in a zero byte, which cuts off the ending the server adds: their models have none."""
    return name.split('\0')[0] if '\0' in name else name + '.vmo'


def spawns(b, at, names):
    """One ModelSpawn at `at`: rewrites its name in place, returns where it ends."""
    flags = struct.unpack_from('<I', b, at)[0]; at += FIXED.size + (24 if flags & 4 else 0)
    n = struct.unpack_from('<I', b, at)[0]; at += 4; assert 0 < n < 200, n
    old = b[at:at + n].decode('latin-1'); assert re.search(r'\.(wmo|m2|mdx|mdl)\0?$', old, re.I), repr(old)
    new = rename(old); b[at:at + n] = new.encode('latin-1'); names[old] = new
    return at + n


def main(src, here, out):
    for d in ('maps', 'mmaps', 'vmaps'):
        p = os.path.join(out, d); assert not os.path.isdir(p), p; os.makedirs(p)
    for d in ('maps', 'mmaps'):
        fs = [f for f in os.listdir(os.path.join(src, d)) if re.match(r'2997(\d{4})?\.m', f)]
        for f in fs: shutil.copy(os.path.join(src, d, f), os.path.join(out, d, f))
        print(d, len(fs))
    names = {}; v = os.path.join(src, 'vmaps')
    for f in sorted(os.listdir(v)):
        if not f.startswith('2997'): continue
        b = bytearray(open(os.path.join(v, f), 'rb').read()); assert b[:8] == b'VMAP_4.8', f
        if f.endswith('.vmtile'):
            n = struct.unpack_from('<I', b, 8)[0]; at = 12
            for _ in range(n): at = spawns(b, at, names) + 4                    # and its index in the tree
            assert at == len(b), (f, at, len(b))
        open(os.path.join(out, 'vmaps', f), 'wb').write(b)
    new = same = 0; other = []
    for old, name in sorted(names.items()):
        a = open(os.path.join(v, file(old)), 'rb').read(); p = os.path.join(here, 'vmaps', file(name))
        if os.path.exists(p):
            if open(p, 'rb').read() == a: same += 1
            else: other.append(name)
        else: open(os.path.join(out, 'vmaps', file(name)), 'wb').write(a); new += 1
    # a prop the client has already is drawn as the client has it, so its own collision is the right one; a building would be a miss of stage_land.py
    assert all('.m2' in x.lower() for x in other), ('other buildings of these names', other)
    print('props that stay as Centurion has them:', sorted({x.strip('\0') for x in other}))
    print('vmaps: %d models, %d Centurion has, %d new; own names: %s' % (len(names), same, new, sorted(n for o, n in names.items() if o != n)))


main(*sys.argv[1:4])
