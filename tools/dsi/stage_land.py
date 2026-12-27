"""The land of Darkspear Islands (map 2997) as Centurion needs it, out of the converted Forever land.

    python stage_land.py <converted stage>[;<second source>] <out stage> [--report-only]

Walks everything the 25 tiles name (textures, models, buildings and what those name in turn) and copies what a Centurion player lacks:
the installed client's archives without the optional packs and without Eternity's (chain.py). The second source is Eternity's pack unpacked
(live_pack.py): some objects the battleground stands up are in there only.

A building Forever reshaped under a name Centurion's world already uses is NOT put over the old one. It ships under a name of its own, and
the tiles name that: `world\\wmo\\...\\magetower.wmo` becomes `world\\dsi\\...\\_agetower.wmo`. The new name is as long as the old one, so the
tile is patched in place, and its file name differs, because the server's collision files are kept by file name alone.
"""
import os, re, shutil, struct, sys
ETERNITY = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
sys.path.insert(0, os.path.join(ETERNITY, 'art'))
import chain

MAP = '2997'


def chunks(b, p=0, end=None):
    end = len(b) if end is None else end
    while p + 8 <= end:
        t, n = b[p:p + 4][::-1].decode('latin-1'), struct.unpack_from('<I', b, p + 4)[0]
        yield t, p + 8, n
        p += 8 + n


def names(blob): return [s.decode('latin-1') for s in blob.split(b'\0') if s]


def own_name(path):
    """world\\wmo\\a\\b.wmo -> world\\dsi\\a\\_.wmo, same length"""
    head, tail = path.rsplit('\\', 1)
    assert head.lower().startswith('world\\wmo\\'), path
    return head[:6] + 'dsi' + head[9:] + '\\_' + tail[1:]


class Stage:
    def __init__(self, src):
        self.at, self.rel = {}, {}
        for one in reversed(src.split(';')):                              # the first source wins
            for d, _, fs in os.walk(one):
                for f in fs: p = os.path.join(d, f); r = os.path.relpath(p, one); self.at[r.lower()] = p; self.rel[r.lower()] = r
        self.chain = chain.Chain()

    def new(self, p):
        q = self.at.get(p.lower()); return open(q, 'rb').read() if q else None

    def old(self, p): return self.chain.read(p) if self.chain.where(p) else None


class Walk:
    def __init__(self, src):
        self.s = Stage(src); self.ship, self.seen, self.renamed, self.missing, self.kept = {}, set(), {}, [], []

    def take(self, path, must=True, by=''):
        """bytes of the file this map is to see; notes whether it ships"""
        k = path.lower(); new, old = self.s.new(path), self.s.old(path)
        if k in self.seen: return new if new is not None and old is None else old if old is not None else new
        self.seen.add(k)
        if old is not None:
            if new is not None and new != old: self.kept.append(path)     # Centurion's own stays
            return old
        if new is None:
            if must: self.missing.append((path, by))
            return None
        self.ship[path] = new; return new

    def m2(self, path, by):
        path = re.sub(r'\.(mdx|mdl)$', '.m2', path, flags=re.I)
        if path.lower() in self.seen: return
        b = self.take(path, True, by)
        if b is None: return
        root = path[:-3]; assert b[:4] == b'MD20' and struct.unpack_from('<I', b, 4)[0] == 264, path
        for i in range(max(1, struct.unpack_from('<I', b, 0x44)[0])): self.take('%s%02d.skin' % (root, i), True, path)
        n, o = struct.unpack_from('<II', b, 0x50)
        for i in range(n):
            kind, _, ln, at = struct.unpack_from('<4I', b, o + i * 16)
            if kind == 0 and ln > 1: self.take(b[at:at + ln - 1].split(b'\0')[0].decode('latin-1'), True, path)
        n, o = struct.unpack_from('<II', b, 0x1C)                        # sequences kept in files of their own
        for i in range(n):
            a, v = struct.unpack_from('<HH', b, o + i * 64); fl = struct.unpack_from('<I', b, o + i * 64 + 12)[0]
            if not fl & 0x20 and not fl & 0x40: self.take('%s%04d-%02d.anim' % (root, a, v), False, path)

    def wmo(self, path):
        """buildings: whole or not at all, because a root and its parts belong together"""
        if path.lower() in self.seen: return
        new, old = self.s.new(path), self.s.old(path); parts = lambda b: struct.unpack_from('<I', b, b.index(b'DHOM') + 8 + 4)[0]
        self.seen.add(path.lower())
        if new is None and old is None: self.missing.append((path, 'tile')); return
        files = lambda b: [path] + ['%s_%03d.wmo' % (path[:-4], i) for i in range(parts(b))]
        use = old
        if new is not None:
            n = {f: self.s.new(f) for f in files(new)}; lost = [f for f, b in n.items() if b is None]
            if lost and old is None: self.missing += [(f, path) for f in lost]
            changed = old is None or lost and False or any(b != self.s.old(f) for f, b in n.items() if b is not None)
            if changed:
                assert not lost, lost
                to = own_name(path) if old is not None else path
                if to != path: self.renamed[path.lower()] = to
                for f, b in n.items(): self.ship[to if f == path else to[:-4] + f[len(path) - 4:]] = b
                use = new
        root = use
        for t, p, ln in chunks(root):
            blob = root[p:p + ln]
            if t == 'MOTX':
                for x in names(blob): self.texture(x, path)
            elif t == 'MODN':
                for x in names(blob): self.m2(x, path)
            elif t == 'MOSB' and blob.strip(b'\0'): self.m2(names(blob)[0], path)

    def texture(self, path, by):
        self.take(path, True, by)

    def tiles(self):
        d = 'World\\Maps\\%s\\' % MAP; out = {}
        for k, p in sorted(self.s.at.items()):
            if not k.startswith(d.lower()): continue
            b = bytearray(open(p, 'rb').read()); rel = d + os.path.basename(p)
            if k.endswith('.adt'):
                for t, q, ln in list(chunks(b)):
                    blob = bytes(b[q:q + ln])
                    if t == 'MTEX':
                        for x in names(blob):
                            self.texture(x, rel)
                            if not x.lower().endswith('_s.blp'): self.take(x[:-4] + '_s.blp', False, rel)
                    elif t == 'MMDX':
                        for x in names(blob): self.m2(x, rel)
                    elif t == 'MWMO':
                        for x in names(blob): self.wmo(x)
                        at = 0
                        for x in blob.split(b'\0'):
                            to = self.renamed.get(x.decode('latin-1').lower())
                            if to: assert len(to) == len(x); b[q + at:q + at + len(x)] = to.encode('latin-1')
                            at += len(x) + 1
            out[rel] = bytes(b)
        self.ship.update(out)


def main():
    src, out = sys.argv[1:3]; w = Walk(src); w.tiles()
    for x in EXTRA_FILES(w.s): w.take(x, True, 'extra')
    for m in EXTRA_MODELS: w.m2(m, 'extra')
    print('%d files named, %d ship, %.1f MB' % (len(w.seen), len(w.ship), sum(map(len, w.ship.values())) / 1e6))
    print('buildings under a name of their own:'); [print('  %s -> %s' % x) for x in sorted(w.renamed.items())]
    print("Centurion's own kept although Forever's differs: %d" % len(w.kept)); [print('  ' + x) for x in sorted(w.kept)]
    print('missing: %d' % len(w.missing)); [print('  %s   (%s)' % x) for x in w.missing]
    if '--report-only' in sys.argv: return
    if os.path.isdir(out): shutil.rmtree(out)
    for r, b in w.ship.items():
        p = os.path.join(out, r); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)


def EXTRA_FILES(s):
    """what no tile names: loading screen, zone map, minimap"""
    return [s.rel[k] for k in sorted(s.at) if 'darkspearislands' in k or 'minimap\\eternity_2997_' in k]


# objects the battleground script stands up (rows.json, GameObjectDisplayInfo and CreatureModelData)
EXTRA_MODELS = ['world\\generic\\pvp\\ctfflags\\neutralctfflag.m2', 'spells\\battlefieldbanner_neutral_post01.m2', 'world\\expansion02\\doodads\\generic\\human\\hu_portcullis.m2',
                'world\\azeroth\\zulgurub\\activedoodads\\doors\\zulgurub_pendoor_gate.m2', 'world\\critter\\fish\\fishpiranha01.m2']
if __name__ == '__main__': main()
