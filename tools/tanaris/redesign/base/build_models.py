"""Makes the war's buildings out of WoW's own: a model a creature can wear for each side, and one invisible, solid shell for both.

    python build_models.py <out folder>

Writes World/TanarisBG/War<name><A|H>.m2, War<name>Col.m2 and their skins, models.json (sizes for the tables) and sheet.png to look at.
The conversion is tools/tanaris/wmo2m2.py; this adds the choice of rooms, the closed doorways, the size and the roof colours.
"""
import io, json, math, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', '..'), os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art']
import chain, wmo2m2
from buildings import BUILDINGS
C = chain.Chain(); chunks = wmo2m2.chunks
DOOR = 'DUNGEONS\\TEXTURES\\WOOD\\MM_WOODROOF_01.BLP'                      # planks, on every doorway that is walled up


def read(path, keep):
    """Materials, vertices, normals, uvs, triangles (a, b, c, material) of the rooms that stay, doorways to the others closed."""
    d = C.read(path); ch = chunks(d); motx = d[ch['MOTX'][0]:sum(ch['MOTX'])]; names = d[ch['MOGN'][0]:sum(ch['MOGN'])]; text = lambda b, o: b[o:b.index(b'\0', o)].decode()
    mats = []
    for i in range(ch['MOMT'][1] // 64):
        flags, _, blend, tex = struct.unpack_from('<4I', d, ch['MOMT'][0] + i * 64); mats.append(dict(flags=flags, blend=blend, tex=text(motx, tex)))
    door = len(mats); mats.append(dict(flags=4, blend=0, tex=DOOR)); V, N, U, T = [], [], [], []; groups = {}
    for g in range(struct.unpack_from('<2I', d, ch['MOHD'][0])[1]):
        b = C.read('%s_%03d.wmo' % (path[:-4], g)); o, s = chunks(b)['MOGP']; nm, = struct.unpack_from('<I', b, o); start, count = struct.unpack_from('<2H', b, o + 36)
        groups[g] = (keep is None or text(names, nm) in keep, start, count)
        if not groups[g][0]: continue
        sub = chunks(b, o + 68, o + s); base = len(V); vec = lambda k, f: [struct.unpack_from(f, b, q) for q in range(sub[k][0], sum(sub[k]), struct.calcsize(f))]
        V += vec('MOVT', '<3f'); N += vec('MONR', '<3f'); U += vec('MOTV', '<2f')
        for t in range(sub['MOVI'][1] // 6): T.append(tuple(base + k for k in struct.unpack_from('<3H', b, sub['MOVI'][0] + t * 6)) + (b[sub['MOPY'][0] + t * 2 + 1],))
    closed = set()
    for g, (stays, start, count) in groups.items():
        for r in range(start, start + count) if stays else ():
            p, other = struct.unpack_from('<2H', d, ch['MOPR'][0] + r * 8)
            if groups[other][0] or p in closed: continue
            closed.add(p); v0, n = struct.unpack_from('<2H', d, ch['MOPT'][0] + p * 20); q = [struct.unpack_from('<3f', d, ch['MOPV'][0] + (v0 + k) * 12) for k in range(n)]
            nrm = np.array(struct.unpack_from('<3f', d, ch['MOPT'][0] + p * 20 + 4)); side = np.array((-nrm[1], nrm[0], 0)) if abs(nrm[2]) < .9 else np.array((1., 0, 0)); up = np.cross(nrm, side); base = len(V)
            for k in q: V.append(k); N.append(tuple(nrm)); U.append((float(np.dot(k, side)) / 4, float(np.dot(k, up)) / 4))
            for k in range(1, n - 1): T += [(base, base + k, base + k + 1, door)]
    return mats, V, N, U, T, len(closed)


def seated(m2):
    """The model with one attachment, 0, at its origin: a vehicle's seat is measured from it."""
    at = len(m2); assert struct.unpack_from('<4I', m2, 240) == (0, 0, 0, 0); m2 = bytearray(m2) + struct.pack('<IHH3f2H4I', 0, 0, 0, 0, 0, 0, 0, 0xFFFF, 0, 0, 0, 0) + struct.pack('<2H', 0, 0)
    struct.pack_into('<4I', m2, 240, 1, at, 1, at + 40); return bytes(m2)


def place(b, V, N):
    a = math.radians(b['turn']); c, s = math.cos(a), math.sin(a); R = np.array(((c, -s, 0), (s, c, 0), (0, 0, 1))); mid = np.array((*b['centre'], -b.get('lift', 0)))
    return [tuple(map(float, v)) for v in (np.array(V) - mid) @ R.T * b['scale']], [tuple(map(float, n)) for n in np.array(N) @ R.T]


TEX = {}
def tex(p):
    if p not in TEX: TEX[p] = np.asarray(Image.open(io.BytesIO(C.read(p))).convert('RGB').resize((128, 128)), np.float32)
    return TEX[p]


def draw(mats, V, U, T, yaw, W=560, pitch=24):
    """The model from the front, `yaw` degrees to the side, over level ground with a six-foot man at its door."""
    v = np.array(V); a, b = math.radians(yaw), math.radians(pitch); f = np.array((math.cos(a), math.sin(a), 0)); r = np.array((-math.sin(a), math.cos(a), 0)); d = f * math.cos(b) + np.array((0, 0, math.sin(b))); u = np.cross(d, r)
    s = W / 62; to = lambda p: np.stack((p @ r * s + W / 2, W * .72 - p @ u * s, p @ d), 1); img = np.full((W, W, 3), (92, 112, 134), np.float32); z = np.full((W, W), -1e9); L = np.array((.45, .35, .82)); uv = np.array(U)
    front = v[:, 0].max() + 3
    def tri(P, col):
        ar = (P[1, 0] - P[0, 0]) * (P[2, 1] - P[0, 1]) - (P[2, 0] - P[0, 0]) * (P[1, 1] - P[0, 1])
        if abs(ar) < .02: return
        x0, x1 = int(max(0, P[:, 0].min())), int(min(W - 1, P[:, 0].max() + 1)); y0, y1 = int(max(0, P[:, 1].min())), int(min(W - 1, P[:, 1].max() + 1))
        if x1 < x0 or y1 < y0: return
        x, y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1)); w1 = ((x - P[0, 0]) * (P[2, 1] - P[0, 1]) - (P[2, 0] - P[0, 0]) * (y - P[0, 1])) / ar; w2 = ((P[1, 0] - P[0, 0]) * (y - P[0, 1]) - (x - P[0, 0]) * (P[1, 1] - P[0, 1])) / ar; w0 = 1 - w1 - w2
        q = w0 * P[0, 2] + w1 * P[1, 2] + w2 * P[2, 2]; k = (w0 >= 0) & (w1 >= 0) & (w2 >= 0) & (q > z[y0:y1 + 1, x0:x1 + 1])
        if k.any(): img[y0:y1 + 1, x0:x1 + 1][k] = col(w0, w1, w2)[k] if callable(col) else col; z[y0:y1 + 1, x0:x1 + 1][k] = q[k]
    P = to(v)
    for i, j, k, m in T:
        if m == 255: continue
        n = np.cross(v[j] - v[i], v[k] - v[i]); n = n / (np.linalg.norm(n) + 1e-9)
        if not mats[m]['flags'] & 4 and n @ d < 0: continue                 # the client does not draw a wall from behind either
        sh = .5 + .5 * abs(n @ L); t = tex(mats[m]['tex']); q = uv[[i, j, k]]
        tri(P[[i, j, k]], lambda w0, w1, w2: t[((w0 * q[0, 1] + w1 * q[1, 1] + w2 * q[2, 1]) % 1 * 128).astype(int) % 128, ((w0 * q[0, 0] + w1 * q[1, 0] + w2 * q[2, 0]) % 1 * 128).astype(int) % 128] * sh)
    G = to(np.array(((-60, -60, 0), (60, -60, 0), (60, 60, 0), (-60, 60, 0.)))); [tri(G[list(t)], np.array((196, 168, 112.))) for t in ((0, 1, 2), (0, 2, 3))]
    man = to(np.array([(front, 0, 0), (front, 0, 2.0)])); im = Image.fromarray(img.clip(0, 255).astype(np.uint8)); ImageDraw.Draw(im).line([tuple(man[0, :2]), tuple(man[1, :2])], fill=(20, 20, 160), width=max(3, int(s * .8))); return im


def main(out):
    dest = os.path.join(out, 'World', 'TanarisBG'); os.makedirs(dest, exist_ok=True); info = {}; sheet = Image.new('RGB', (560 * 4, 580 * len(BUILDINGS)))
    for i, b in enumerate(BUILDINGS):
        for side in (0, 1):
            mats, V, N, U, T, closed = read(b['wmo'][side], b['keep']); V, N = place(b, V, N)
            if 'drop' in b: lo, hi = np.array(b['drop']); P = np.array(V); T = [t for t in T if (P[list(t[:3])] < lo).any() or (P[list(t[:3])] > hi).any()]
            for m in mats if side == 0 else (): m['tex'] = b.get('swap', {}).get(m['tex'], m['tex'])
            name = 'War' + b['key'] + 'AH'[side]; m2, skin, st = wmo2m2.convert(mats, V, N, U, T, name)
            open(os.path.join(dest, name + '.m2'), 'wb').write(seated(m2)); open(os.path.join(dest, name + '00.skin'), 'wb').write(skin)
            if side == 0:
                col = 'War' + b['key'] + 'Col'; m2, skin, cs = wmo2m2.convert(mats, V, N, U, T, col, True); open(os.path.join(dest, col + '.m2'), 'wb').write(m2); open(os.path.join(dest, col + '00.skin'), 'wb').write(skin)
            P = np.array(V); used = sorted({k for t in T for k in t[:3]}); P = P[used]; low = P[P[:, 2] < 4]                          # what stands on the ground
            size = dict(box=[P.min(0).round(2).tolist(), P.max(0).round(2).tolist()], front=round(float(low[:, 0].max()), 1), radius=round(float(np.hypot(low[:, 0], low[:, 1]).max()), 1), under=round(float(-P[:, 2].min()), 1))
            info[name] = size; print('%-16s %5d triangles, %2d textures, %2d doorways closed, solid %5d;' % (name, st['tris'], st['textures'], closed, st['ctris']), size, flush=True)
            for k, yaw in enumerate((35, -35)): sheet.paste(draw(mats, V, U, T, yaw), ((side * 2 + k) * 560, i * 580 + 20))
        ImageDraw.Draw(sheet).text((6, i * 580 + 4), b['key'], fill='white')
    json.dump(info, open(os.path.join(out, 'models.json'), 'w'), indent=1); sheet.save(os.path.join(out, 'sheet.png'))


if __name__ == '__main__': main(sys.argv[1])
