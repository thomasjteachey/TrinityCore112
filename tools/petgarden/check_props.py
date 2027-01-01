"""check_props.py   does every prop of garden.py stand on (or in) the ground? Reads the models from the installed client.

FLOATS   no point of the model touches the ground
BURIED   a flat thing (the toy train, starfish) goes into the ground on one side
OPEN     an open rim of the model (rocks and bushes have no bottom) shows above the ground: one can look in from there
Prints one line for each prop that is wrong, and how much it must go down (or be moved into the wall) to be right. Exit code 1 if any."""
import math, os, struct, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools'), 'art')]
import garden as g


class Models:
    def __init__(self):
        from chain import Chain
        self.chain, self.memo = Chain(), {}

    def __call__(self, name):
        """points (n x 3), triangles (n x 3), indices of the points on an open rim"""
        if name not in self.memo:
            m2, skin = self.chain.read(name), self.chain.read(name[:-3] + '00.skin')
            n, at = struct.unpack_from('<2I', m2, 0x3c)
            v = np.array([struct.unpack_from('<3f', m2, at + 48 * i) for i in range(n)])
            ni, ai, nt, at = struct.unpack_from('<4I', skin, 4)
            idx = np.frombuffer(skin, '<u2', ni, ai); tri = idx[np.frombuffer(skin, '<u2', nt, at)].reshape(-1, 3)
            weld, first = {}, np.zeros(n, int)
            for i, p in enumerate(np.round(v, 3)): first[i] = weld.setdefault(tuple(p), i)
            edges = {}
            for t in first[tri]:
                for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                    if a != b: edges[min(a, b), max(a, b)] = edges.get((min(a, b), max(a, b)), 0) + 1
            self.memo[name] = v, tri, np.array(sorted({i for e, k in edges.items() if k == 1 for i in e}), int)
        return self.memo[name]


def placed(v, x, y, z, o, s):
    a = math.radians(o); c, d = math.cos(a), math.sin(a); v = v * s
    return np.column_stack([x + v[:, 0] * c - v[:, 1] * d, y + v[:, 0] * d + v[:, 1] * c, z + v[:, 2]])


def drawn(x, y):
    """the ground as the client draws it: each cell of 4.17 yards is four triangles round its middle"""
    U = g.UNIT; a, b = (g.TILE / 2 - x) / U, (g.TILE / 2 - y) / U; i, j = np.floor(a), np.floor(b); a, b = a - i - .5, b - j - .5
    at = lambda di, dj: g.height(g.TILE / 2 - (i + di) * U, g.TILE / 2 - (j + dj) * U)
    mid = at(.5, .5); ns = np.abs(a) >= np.abs(b); far = np.where(ns, np.abs(a), np.abs(b)) * 2
    along = np.where(ns, b, a) / np.maximum(far, 1e-9) + .5
    p = np.where(ns, np.where(a < 0, at(0, 0), at(1, 0)), np.where(b < 0, at(0, 0), at(0, 1)))
    q = np.where(ns, np.where(a < 0, at(0, 1), at(1, 1)), np.where(b < 0, at(1, 0), at(1, 1)))
    return mid * (1 - far) + (p * (1 - along) + q * along) * far


SOLID = ('CliffRock',)                                                              # closed but for the bottom; leaves are open everywhere


def wrong(models, prop):
    m, x, y, z, o, s = prop
    v, tri, rim = models(m); p = placed(v, x, y, z, o, s)
    over = p[:, 2] - drawn(p[:, 0], p[:, 1])
    if 'Waterfall' in m or 'Kite' in m: return None
    low = p[:, 2] < p[:, 2].min() + max(.15, .06 * np.ptp(p[:, 2]))                 # the foot: all of it should be in the ground
    if over.min() > .05: return 'FLOATS', over.min()
    if any(k in m for k in ('ToyTrain', 'Starfish', 'Blanket')) and over[low].min() < -(.15 if 'Starfish' in m else .1): return 'BURIED', -over[low].min()
    if any(k in m for k in SOLID):
        bad = over[rim] if len(rim) else np.zeros(1)
        if bad.max() > .05: return 'OPEN', bad.max()
    elif over[low].max() > .2 * max(1, np.ptp(p[:, 2]) / 4): return 'FOOT', over[low].max()
    return None


if __name__ == '__main__':
    models, n = Models(), 0
    for i, prop in enumerate(g.props()):
        w = wrong(models, prop)
        if w: n += 1; print('%3d %-6s %.2f  %-26s at (%.1f, %.1f) z %.1f scale %.2f' % (i, w[0], w[1], os.path.basename(prop[0]), prop[1], prop[2], prop[3], prop[5]))
    print(n, 'of', len(g.props()), 'props are wrong'); sys.exit(n > 0)
