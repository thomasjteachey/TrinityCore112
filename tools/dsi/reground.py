"""Better ground for pieces of land with more than four textures, in tiles that are already made.   python reground.py <folder with 2997_x_y.adt> [picture.png]

convert_map.py keeps the four strongest textures of a chunk and drops the rest, so a road ended in a straight line where a chunk had six.
Here a texture that has no place goes into the one that looks most like it (two dirts are the same picture, moss root and its see-through
twin nearly so), and the four are the ones that change the picture least, the rim counting most, because that is where the neighbour shows.
Texture lists, sizes and everything else in a tile stay: four layers were written before and four are written now.
"""
import io, itertools, os, re, struct, sys
ETERNITY = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
sys.path.insert(0, os.path.join(ETERNITY, 'world'))
import numpy as np
from PIL import Image
from worldlib import Forever
from convert_map import alpha_big

RIM = np.ones((64, 64), np.float32); RIM[:3] = RIM[-3:] = RIM[:, :3] = RIM[:, -3:] = 6; RIM /= RIM.sum()


def weights(L):
    W = np.zeros((len(L), 64, 64), np.float32)
    for i, l in enumerate(L[1:], 1):
        if l['alpha'] is not None: W[i] = alpha_big(l)
    W[0] = np.clip(1 - W[1:].sum(0), 0, 1); return W / np.maximum(W.sum(0), 1e-6)


def dropped(W):
    """what the converter made of it"""
    keep = sorted(sorted(range(len(W)), key=lambda i: -W[i].mean())[:4]); V = W[keep]; s = V.sum(0); V = np.where(s > 0.02, V / np.maximum(s, 1e-6), 0); V[0] += s <= 0.02
    return keep, V


class Looks:
    def __init__(self, F, tiles):
        self.F, self.of = F, {}
        for t in tiles:
            for f, n in zip(t['tex_fdids'], t['textures']):
                if f not in self.of:
                    a = np.asarray(Image.open(io.BytesIO(F.read(f))).convert('RGB').resize((128, 128)), np.float32); self.of[f] = (re.sub(r'(alpha)?\d*(_s)?\.blp$', '', F.name(f).split('/')[-1]), a.mean((0, 1)), a.mean(2).std())

    def far(self, a, b):
        if a == b: return 0.0
        (n, c, s), (m, d, r) = self.of[a], self.of[b]
        return (4.0 if n == m else 12.0) + float(np.abs(c - d).sum()) / 3 + abs(float(s - r)) / 2 + (25.0 if ('road' in n) != ('road' in m) else 0.0)


def choose(W, fids, looks):
    n = len(W); D = np.array([[looks.far(a, b) for b in fids] for a in fids]); amount = (W * RIM).sum((1, 2)); best = None
    for keep in itertools.combinations(range(n), 4):
        to = [i if i in keep else min(keep, key=lambda k: D[i, k]) for i in range(n)]; cost = sum(amount[i] * D[i, to[i]] for i in range(n))
        if best is None or cost < best[0]: best = (cost, keep, to)
    cost, keep, to = best; V = np.zeros((4, 64, 64), np.float32)
    for i in range(n): V[keep.index(to[i])] += W[i]
    return cost, list(keep), V


def lowq(V):
    best = V.reshape(4, 8, 8, 8, 8).mean((2, 4)).argmax(0); out = bytearray(16)
    for y in range(8): struct.pack_into('<H', out, 2 * y, sum(int(best[y, x]) << (2 * x) for x in range(8)))
    return bytes(out)


def main(folder, picture=None):
    F = Forever(2997); tiles = {xy: F.tile(*xy) for xy in sorted(F.tiles)}; looks = Looks(F, tiles.values()); done = same = 0; costs, shown = [], {}
    for (x, y), t in tiles.items():
        path = os.path.join(folder, '2997_%d_%d.adt' % (x, y)); b = bytearray(open(path, 'rb').read()); before = bytes(b)
        cin = b.index(b'NICM') + 8; assert t['textures'], path
        for i, c in enumerate(t['chunks']):
            L = c['layers']
            if not L: continue
            at = struct.unpack_from('<I', b, cin + i * 16)[0]; assert b[at:at + 4] == b'KNCM'
            h = at + 8; ix, iy, n = struct.unpack_from('<3I', b, h + 4); assert (ix, iy) == (c['ix'], c['iy']) and n == min(4, len(L))
            ly, al = at + struct.unpack_from('<I', b, h + 0x1C)[0], at + struct.unpack_from('<I', b, h + 0x24)[0]; assert b[ly:ly + 4] == b'YLCM' and b[al:al + 4] == b'LACM'
            ly += 8; al += 8; W = weights(L)
            byte = lambda v: (np.clip(v, 0, 1) * 255 + .5).astype(np.uint8).tobytes()
            keep, V = (list(range(n)), W) if len(L) <= 4 else dropped(W)
            old = b''.join(struct.pack('<4I', L[k]['tex'], L[k]['flags'] & 0x4FF & ~0x300 | (0x100 if j else 0), max(0, j - 1) * 4096, L[k]['effect']) for j, k in enumerate(keep))
            if b[ly:ly + 16 * n] == old and b[al:al + 4096 * (n - 1)] == b''.join(byte(v) for v in V[1:]): same += 1    # the writer below writes what the converter wrote
            fids = [t['tex_fdids'][l['tex']] for l in L]; col = np.array([looks.of[f][1] for f in fids])
            if picture and x in (28, 29) and y in (31, 32): shown[x, y, ix, iy] = [np.einsum('kyx,kc->yxc', V, col[keep]), None, np.einsum('kyx,kc->yxc', W, col)]
            if len(L) > 4:
                cost, keep, V = choose(W, fids, looks); costs.append((cost, x, y, ix, iy, len(L))); done += 1
                b[ly:ly + 64] = b''.join(struct.pack('<4I', L[k]['tex'], L[k]['flags'] & 0x4FF & ~0x300 | (0x100 if j else 0), max(0, j - 1) * 4096, L[k]['effect']) for j, k in enumerate(keep))
                b[al:al + 3 * 4096] = b''.join(byte(v) for v in V[1:]); b[h + 0x40:h + 0x50] = lowq(V)
            if (x, y, ix, iy) in shown: shown[x, y, ix, iy][1] = np.einsum('kyx,kc->yxc', V, col[keep])
        assert len(b) == len(before)
        if b != before: open(path, 'wb').write(b)
    costs.sort(reverse=True); print('%d pieces with ground, %d as the converter wrote them, %d with more than four textures done again' % (sum(bool(c['layers']) for t in tiles.values() for c in t['chunks']), same, done))
    print('largest changes left (0 none, about 25 a different ground everywhere):', [(round(c[0], 1), *c[1:]) for c in costs[:8]], 'mean %.2f' % (sum(c[0] for c in costs) / max(1, len(costs))))
    if picture:
        im = Image.new('RGB', (3 * 1024 + 40, 1024), 'white')
        for (x, y, ix, iy), three in shown.items():
            for k, a in enumerate(three): im.paste(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((32, 32)), (k * 1044 + (x - 28) * 512 + ix * 32, (y - 31) * 512 + iy * 32))
        im.save(picture)


if __name__ == '__main__': main(*sys.argv[1:3])
