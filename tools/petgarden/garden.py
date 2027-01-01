"""The Pet Garden: one 533-yard tile of our own, with a walled meadow in the middle of it.

  python garden.py <out dir>        writes World\\Maps\\PetGarden\\PetGarden.wdt and PetGarden_32_32.adt, and preview.png

Garden coordinates: x north, y west, yards from the middle. World = CENTRE + garden, so .go xyz works with either.
The race course in src/server/scripts/Custom/pet_garden.cpp follows this ground: change one, check the other."""
import math, os, struct, sys
import numpy as np

MAP_NAME, AREA_ID = 'PetGarden', 30640
TX, TY = 32, 32
TILE = 1600 / 3; CHUNK = TILE / 16; UNIT = CHUNK / 8; ZP = 32 * TILE
CENTRE = (-TILE / 2, -TILE / 2)
WATER = -0.6
GRASS, FLOWERS, DIRT, ROCK = range(4)
TEXTURES = [('Tileset\\Elwynn\\ElwynnGrassBase.blp', 762), ('Tileset\\Elwynn\\ElwynnFlowerBase.blp', 765),
            ('Tileset\\Elwynn\\ElwynnDirtBase2.blp', 1106), ('Tileset\\Elwynn\\ElwynnRockBaseTest2.blp', 993)]
POND, POND_R = (30.0, 10.0), (17.0, 27.0)
COURSE = [(-38, 6), (-30, 30), (-10, 42), (12, 42), (24, 36), (28, 30), (28, -14), (23, -22), (15, -31), (13, -40), (0, -44), (-12, -44), (-38, -6)]

RING, RING_R = (-14.0, -6.0), 8.0                                                  # where pets fight
TRAILS = [[(-10, 42), (2, 36), (3, 20), (-6, 13), (-24, 15), (-38, 6)],             # the other courses' ways over the lawn
          [(23, -22), (10, -9), (0, 3), (-14, 7), (-38, 6)]]


def step(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)


def noise(x, y, s):
    """smooth, repeatable, about -1..1"""
    return (np.sin(x * .071 * s + 1.3 + 1.7 * np.sin(y * .043 * s)) + np.sin(y * .083 * s - .6 + 1.4 * np.sin(x * .057 * s + 2)) +
            .5 * np.sin((x + y) * .19 * s + .4) + .5 * np.sin((x - y) * .23 * s + 2.1)) / 3


def pond(x, y):
    a = np.arctan2(y - POND[1], x - POND[0])
    return np.hypot((x - POND[0]) / POND_R[0], (y - POND[1]) / POND_R[1]) / (1 + .05 * np.sin(3 * a + 1) + .03 * np.sin(5 * a))


def rim(x, y):
    a = np.arctan2(y, x)
    return np.hypot(x / 57, y / 65) / (1 + .035 * np.sin(4 * a + .5) + .025 * np.sin(7 * a + 2))


def plateau(x, y):
    """0..1: the raised lawn in the east. Steep to the west and south, a walkable slope to the north."""
    west = 1 - step(-37.5, -33.5, y + 1.2 * np.sin(x * .3))
    south = step(-20, -16, x)
    north = 1 - step(16, 46, x)
    return west * south * north


def path_distance(x, y, segments=None):
    best = np.full(np.shape(x), 1e9)
    for (ax, ay), (bx, by) in segments or [(COURSE[i], COURSE[i + 1]) for i in list(range(0, 5)) + [7, 9, 10]]:
        t = np.clip(((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / ((bx - ax) ** 2 + (by - ay) ** 2), 0, 1)
        best = np.minimum(best, np.hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay)))
    return best


def trail_distance(x, y): return path_distance(x, y, [(t[i], t[i + 1]) for t in TRAILS for i in range(len(t) - 1)])


def ring_distance(x, y): return np.hypot(np.asarray(x, float) - RING[0], np.asarray(y, float) - RING[1])


def rough(x, y):
    x, y = np.asarray(x, float), np.asarray(y, float)
    level = step(RING_R + 4, RING_R, ring_distance(x, y))
    h = .8 + .55 * noise(x, y, 1) * (1 - level) + .25 * level
    p = pond(x, y)
    h = np.where(p < 1.25, h * step(1.0, 1.25, p) + (WATER - .05) * (1 - step(1.0, 1.25, p)), h)
    h -= 4.2 * (1 - step(.55, 1.02, p))
    h += 11 * plateau(x, y)
    r = rim(x, y)
    wall = 30 + 5 * noise(x, y, .8) + 3 * noise(x, y, 2.3)
    up = step(1.0, 1.16, r)
    # rock ledges, not a smooth bank
    ledge = up + .035 * np.sin(up * 19) * (up > .02) * (up < .98)
    h = h * (1 - up) + (wall * ledge + h * up * .2)
    far = np.hypot(x, y)
    return h + step(80, 210, far) * (16 + 12 * noise(x, y, .45))


# (x, y, how far it is level, where the lawn is itself again): flat things lie there, and the lawn is not flat
FIELD, FIELD_R = (-26.0, -34.0), (5.7, 3.9)                                         # where everybody has a field of their own: 4 x 3 tiles (PlaceOf in pet_garden.cpp)
PADS = [(5.3, 7.4, 5.4, 8.2), (*FIELD, 6.9, 9.6)]


def height(x, y):
    h = rough(x, y)
    for px, py, near, far in PADS:
        k = step(far, near, np.hypot(np.asarray(x, float) - px, np.asarray(y, float) - py))
        h = h * (1 - k) + rough(px, py) * k
    return h


def slope(x, y, e=1.2):
    return np.hypot(height(x + e, y) - height(x - e, y), height(x, y + e) - height(x, y - e)) / (2 * e)


def slope_x(x, y, e): return (height(x + e, y) - height(x - e, y)) / (2 * e)


def slope_y(x, y, e): return (height(x, y + e) - height(x, y - e)) / (2 * e)


def field_distance(x, y):
    """yards from the field's edge; below 0 in it"""
    dx, dy = np.abs(np.asarray(x, float) - FIELD[0]) - FIELD_R[0], np.abs(np.asarray(y, float) - FIELD[1]) - FIELD_R[1]
    return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0)


def alphas(x, y):
    """weights of flowers, dirt and rock over the grass, each 0..1"""
    s, p = slope(x, y), pond(x, y)
    rock = step(.75, 1.25, s)
    beach = step(1.42, 1.18, p) if False else 1 - step(1.12, 1.4, p + .06 * noise(x, y, 3))
    path = .85 * (1 - step(1.1, 3.0, path_distance(x, y) + .7 * noise(x, y, 4)))
    trail = .5 * (1 - step(.8, 2.4, trail_distance(x, y) + .7 * noise(x, y, 4)))
    ring = .95 * (1 - step(RING_R - .6, RING_R + .5, ring_distance(x, y) + .3 * noise(x, y, 6)))
    field = .9 * (1 - step(-.5, .7, field_distance(x, y) + .35 * noise(x, y, 6)))
    dirt = np.maximum.reduce([beach, path, trail, ring, field]) * (1 - rock)
    flowers = step(.25, .7, noise(x + 40, y - 15, 1.9)) * (1 - step(.3, .6, s)) * (1 - dirt)
    return flowers * (1 - rock), dirt, rock


def world(x, y): return CENTRE[0] + x, CENTRE[1] + y


# ------------------------------------------------------------------------------------------------ props
D = 'World\\Kalimdor\\Durotar\\PassiveDoodads\\Trees\\DurotarPalm0%d.m2'
E_ = 'World\\Azeroth\\Elwynn\\PassiveDoodads\\'
G = 'World\\Generic\\'
FRUIT_TREES = [(-22, -20), (8, 27), (6, -19), (-26, 49), (-46, -25)]       # run, swim, fly, power, stamina
# Fruit hangs under the crown, and nobody reaches higher than five yards: small palms that lean over the lawn, their crown LEAN yards from the foot.
FRUIT_PALM, FRUIT_SCALE, LEAN, HANG = D % 2, .64, 4.75, 5.05


def crown(k):
    """the middle of fruit tree k's crown on the ground, and the way the tree faces to lean there: towards the middle of the garden"""
    x, y = FRUIT_TREES[k]; far = math.hypot(x, y)
    return x - LEAN * x / far, y - LEAN * y / far, math.degrees(math.atan2(x, -y))


def fruits(k):
    """where tree k's three pieces hang (their middles)"""
    x, y, o = crown(k); z = min(float(height(*FRUIT_TREES[k])), float(height(x, y))) - .2 + HANG
    return [(x + .95 * math.cos(math.radians(o + 90 + 120 * i)), y + .95 * math.sin(math.radians(o + 90 + 120 * i)), z - .12 * i) for i in range(3)]


def props():
    """(model, x, y, z or None for the ground, facing in degrees, scale)"""
    out = []
    add = lambda m, x, y, o=0, s=1.0, z=None, dz=0.0: out.append((m, x, y, (float(height(x, y)) if z is None else z) + dz, o, s))
    rng = np.random.default_rng(12)
    add(E_ + 'Waterfall\\ElwynnMediumWaterfall01.m2', 52.5, 10, 180, 1.1, WATER - .3)
    for i, (x, y) in enumerate(FRUIT_TREES): add(FRUIT_PALM, x, y, crown(i)[2], FRUIT_SCALE, dz=-.2)
    for x, y, k, o in ((13, 46, 3, 30), (46, 33, 1, 200), (47, -18, 3, 100), (-50, 27, 3, 0), (-50, -8, 1, 60), (-8, -28, 2, 210), (20, -52, 3, 90), (-6, -56, 1, 20), (-10, 56, 1, 140)):
        add(D % k, x, y, o, .95 + .02 * k, dz=-.2)
    add('World\\Kalimdor\\ThousandNeedles\\PassiveDoodads\\RacingFlags\\RacingFlag01.m2', -38, 0, 90, 1.0)
    add(G + 'Tauren\\Passive Doodads\\BallAndHoop\\TaurenBallHoopStand.m2', -2, -7, 40, .8)
    add(G + 'Tauren\\Passive Doodads\\BallAndHoop\\TaurenLeatherBall.m2', -4, -4, 0, 1.6)
    add(G + 'Tauren\\Passive Doodads\\BallAndHoop\\TaurenLeatherBall.m2', -24, 22, 70, 2.2)
    add(G + 'Human\\Passive Doodads\\Toys\\ToyTrain_01.m2', 4, 10, 0, 1.0, dz=.04)
    add('World\\Goober\\G_BlanketUmbrella.m2', 7, 4, 200, 1.0, dz=.1)
    for i, (x, y) in enumerate(((-17, 22), (-4, 29), (-30, -8))): add(G + 'Tauren\\Passive Doodads\\Kites\\TaurenKite0%d.m2' % (i + 1), x, y, i * 90, 1.2)
    for i, (x, y) in enumerate(((12.4, -2.1), (9.5, -6), (14.5, 36.6), (15, -12), (10.3, 18.5))):       # where the beach is level
        add(('World\\Expansion02\\Doodads\\BoreanTundra\\Beach\\Borean_Starfish_01.m2', 'World\\Kalimdor\\Azshara\\PassiveDoodads\\SeaShells\\AzsharaShell0%d.m2' % (i + 1))[i % 2], x, y, (300, 77, 90, 231, 90)[i], (.45, .6)[i % 2])
    for i in range(8):                                                             # the ring's edge
        a = math.radians(22.5 + 45 * i)
        add(E_ + 'Detail\\ElwynnFlower0%d.m2' % (i % 2 + 1), RING[0] + (RING_R + .6) * math.cos(a), RING[1] + (RING_R + .6) * math.sin(a), 40 * i, 1.3, dz=-.1)
    for a in (90, 270):
        add('World\\Kalimdor\\ThousandNeedles\\PassiveDoodads\\RacingFlags\\RacingFlag01.m2', RING[0] + (RING_R + .8) * math.cos(math.radians(a)), RING[1] + (RING_R + .8) * math.sin(math.radians(a)), a, .6)
    # the field: fenced but for the side towards the lawn, and what one needs there
    X, Y = FIELD; W, H = FIELD_R[0] + .9, FIELD_R[1] + .9; fence = E_ + 'ElwynnFences\\ElwynnWoodFence01.m2'
    for i in range(3): add(fence, X + W - i * 2 * W / 3, Y - H, 0, 2 * W / 3 / 4.15)                      # its post at the given point, the rails 4.15 to the back
    for i in range(2):
        add(fence, X - W, Y - H + i * H, 270, H / 4.15); add(fence, X + W, Y - H + i * H, 270, H / 4.15)
    add('World\\Azeroth\\Westfall\\PassiveDoodads\\Scarecrow\\WestFallScarecrow.m2', X, Y - FIELD_R[1] + .1, 90, .75, dz=-.1)
    add('World\\Goober\\G_Water_Barrel_01.m2', X - W + .4, Y + H + .6, 0, .7)
    add(G + 'PassiveDoodads\\Misc\\WheelBarrow\\CaveMineWheelBarrow01.m2', X + W + .9, Y + H - .2, 200, .8)
    add('World\\Azeroth\\Karazahn\\PassiveDoodads\\GrainSacks\\KN_GrainSack02.m2', X - W - 1.3, Y + 1, 80, .8)
    add(E_ + 'Shovel\\Shovel.m2', X + W + .05, Y + H + .3, 30, .9, dz=-.25)
    # rocks at the foot of the wall, flowers and ferns about the lawn, a wood on top
    for i in range(30):
        a = 2 * math.pi * (i + .5 * rng.random()) / 30; r = rng.uniform(1.0, 1.05)
        x, y = 57 * r * math.cos(a), 65 * r * math.sin(a)
        if abs(y - 10) < 17 and x > 30 or plateau(x, y) > .1: continue
        if i % 3: add(E_ + 'Bush\\ElwynnBush0%d.m2' % rng.integers(3, 10), x * .92, y * .92, rng.uniform(0, 360), rng.uniform(.7, 1.0), dz=-.4 - .9 * float(slope(x * .92, y * .92)))
        else: add(E_ + 'CliffRocks\\ElwynnCliffRock0%d.m2' % rng.integers(1, 3), x * .94, y * .94, rng.uniform(0, 360), rng.uniform(.6, .9), dz=-1.4)      # nearer the wall it has nothing under it, and a rock has no bottom
    n = 0
    while n < 85:
        x, y = rng.uniform(-54, 40), rng.uniform(-58, 60)
        if rim(x, y) > .95 or pond(x, y) < 1.3 or path_distance(x, y) < 3.5 or trail_distance(x, y) < 3 or ring_distance(x, y) < RING_R + 1.5 or slope(x, y) > .5: continue
        n += 1
        m = (E_ + 'Detail\\ElwynnFlower01.m2', E_ + 'Detail\\ElwynnFlower02.m2', E_ + 'Detail\\ElwynnMushroom01\\ElwynnMushroom01.m2',
             'World\\Azeroth\\Stranglethorn\\PassiveDoodads\\Detail\\StranglethornFern0%d.m2' % (2 if n % 2 else 4),
             'World\\Expansion02\\Doodads\\Scholazar\\Bushes\\Sholazar_FlowerA.m2')[n % 5]
        turn, size = rng.uniform(0, 360), rng.uniform(.9, 1.5)
        if field_distance(x, y) > 2.2: add(m, x, y, turn, size)
    n = 0
    while n < 70:
        a, r = rng.uniform(0, 2 * math.pi), rng.uniform(1.24, 1.9)
        x, y = 57 * r * math.cos(a), 65 * r * math.sin(a)
        if slope(x, y) > .8: continue
        n += 1
        add(E_ + ('Trees\\ElwynnFirTree01.m2' if n % 3 == 0 else 'Trees\\ElwynnTreeMid01.m2' if n % 3 == 1 else 'Trees\\ElwynnTreeCanopy02.m2'), x, y, rng.uniform(0, 360), rng.uniform(.8, 1.1) * (1.6 if n % 3 == 1 else .7), dz=-.8)
    return out


# ------------------------------------------------------------------------------------------------ files
def chunk(magic, data): return magic[::-1].encode() + struct.pack('<I', len(data)) + data


def mcnk(ix, iy, refs):
    wx, wy = ZP - TY * TILE - iy * CHUNK, ZP - TX * TILE - ix * CHUNK
    ox, oy = wx - CENTRE[0], wy - CENTRE[1]
    xs, ys = [], []
    for r in range(17):
        n = 9 if r % 2 == 0 else 8
        xs += [ox - r / 2 * UNIT] * n; ys += [oy - (c + (r % 2) / 2) * UNIT for c in range(n)]
    xs, ys = np.array(xs), np.array(ys)
    h = height(xs, ys)
    # measured as wide as the triangles are: a corner that catches the sun by itself lights up a whole triangle of a dark wall
    nx, ny = -(slope_x(xs, ys, UNIT / 2) + slope_x(xs, ys, UNIT)) / 2, -(slope_y(xs, ys, UNIT / 2) + slope_y(xs, ys, UNIT)) / 2
    n = np.column_stack([nx, ny, np.ones_like(nx)]); n /= np.linalg.norm(n, axis=1, keepdims=True)
    nb = np.clip(np.rint(n * 127), -127, 127).astype(np.int8).tobytes()
    # 64 x 64 texels, rows going south, columns going east; the client repeats row and column 62
    t = np.arange(64) / 63 * CHUNK
    gx, gy = np.meshgrid(ox - t, oy - t, indexing='ij')
    al = alphas(gx, gy)
    mcly, mcal, used = struct.pack('<4I', GRASS, 0, 0, TEXTURES[GRASS][1]), b'', [GRASS]
    for k, a in zip((FLOWERS, DIRT, ROCK), al):
        if a.max() < .04: continue
        q = np.clip(np.rint(a * 15), 0, 15).astype(np.uint8)
        mcly += struct.pack('<4I', k, 0x100, len(mcal), TEXTURES[k][1]); mcal += (q[:, 0::2] | q[:, 1::2] << 4).tobytes(); used.append(k)
    # which layer grows the small grass in each of the 8 x 8 cells, and where nothing grows
    low, none = 0, 0
    w = {GRASS: 1 - np.maximum.reduce(al), FLOWERS: al[0], DIRT: al[1], ROCK: al[2]}
    for r in range(8):
        for c in range(8):
            cell = [w[k][r * 8:r * 8 + 8, c * 8:c * 8 + 8].mean() for k in used]; best = int(np.argmax(cell))
            low |= best << (2 * (r * 8 + c))
            cx, cy = ox - (r + .5) * UNIT, oy - (c + .5) * UNIT
            # tufts here and there: small pets would be lost in a whole meadow of tall grass
            open_lawn = used[best] == GRASS and noise(cx + 40, cy - 25, 9) < .25
            if used[best] in (DIRT, ROCK) or open_lawn or height(cx, cy) < WATER: none |= 1 << (r * 8 + c)
    hdr = bytearray(128); body = b''; at = {}
    for m, d in (('MCVT', h.astype('<f4').tobytes()), ('MCNR', nb), ('MCLY', mcly), ('MCRF', struct.pack('<%dI' % len(refs), *refs)), ('MCAL', mcal)):
        at[m] = 136 + len(body)
        body += m[::-1].encode() + struct.pack('<I', len(d)) + d + (b'\0' * 13 if m == 'MCNR' else b'')
    struct.pack_into('<5I', hdr, 0, 1 if False else 0, ix, iy, len(used), len(refs))
    struct.pack_into('<5I', hdr, 0x14, at['MCVT'], at['MCNR'], at['MCLY'], at['MCRF'], at['MCAL'])
    struct.pack_into('<I', hdr, 0x28, 8 + len(mcal))
    struct.pack_into('<II', hdr, 0x34, AREA_ID, 0)
    struct.pack_into('<QQ', hdr, 0x40, low & (1 << 64) - 1, low >> 64)
    struct.pack_into('<Q', hdr, 0x50, none)
    struct.pack_into('<3f', hdr, 0x68, wx, wy, 0.0)
    return bytes(hdr) + body


def mh2o():
    heads, data = b'', bytearray()
    # The client's waves lift the water over cells whose ground is just above the still water. Without water of their own they cut
    # the shore off in straight lines, so the water goes on for one more cell all round, under the ground.
    at = lambda i, j: (TILE / 2 - (i + np.array([0, 0, 1, 1, .5])) * UNIT, TILE / 2 - (j + np.array([0, 1, 0, 1, .5])) * UNIT)
    under = np.array([[pond(*at(i, j)).min() < 1.3 and height(*at(i, j)).min() < WATER for j in range(128)] for i in range(128)])
    wet = np.zeros_like(under)
    for i, j in zip(*np.where(under)): wet[i - 1:i + 2, j - 1:j + 2] = True
    for iy in range(16):
        for ix in range(16):
            bits = 0
            for r in range(8):
                for c in range(8):
                    if wet[iy * 8 + r, ix * 8 + c]: bits |= 1 << (r * 8 + c)
            if not bits: heads += struct.pack('<3I', 0, 0, 0); continue
            at = 3072 + len(data)
            data += struct.pack('<HHff4BII', 5, 0, WATER, WATER, 0, 0, 8, 8, at + 24, 0) + struct.pack('<Q', bits) + struct.pack('<QQ', bits, 0)
            heads += struct.pack('<3I', at, 1, at + 32)
    return heads + bytes(data)


def main(out):
    d = os.path.join(out, 'World', 'Maps', MAP_NAME); os.makedirs(d, exist_ok=True)
    things = props()
    names = sorted({p[0] for p in things}); offs, blob = [], b''
    for n in names: offs.append(len(blob)); blob += n.encode() + b'\0'
    mddf, refs = b'', [[] for _ in range(256)]
    for k, (m, x, y, z, o, s) in enumerate(things):
        X, Y = world(x, y); px, pz = ZP - Y, ZP - X
        mddf += struct.pack('<II3f3fHH', names.index(m), 0x7A000000 + k, px, z, pz, 0, (o + 180) % 360, 0, int(round(s * 1024)), 0)
        r = 22 if 'Canopy' in m or 'Waterfall' in m else 8
        for iz in range(int((pz - r - TY * TILE) // CHUNK), int((pz + r - TY * TILE) // CHUNK) + 1):
            for ix in range(int((px - r - TX * TILE) // CHUNK), int((px + r - TX * TILE) // CHUNK) + 1):
                if 0 <= ix < 16 and 0 <= iz < 16: refs[iz * 16 + ix].append(k)
    head = [('MTEX', b''.join(t.encode() + b'\0' for t, _ in TEXTURES)), ('MMDX', blob), ('MMID', struct.pack('<%dI' % len(offs), *offs)), ('MWMO', b''), ('MWID', b''),
            ('MDDF', mddf), ('MODF', b''), ('MH2O', mh2o())]
    cells = [mcnk(ix, iy, refs[iy * 16 + ix]) for iy in range(16) for ix in range(16)]
    base = 12 + 8; pos = 12 + 72 + 8 + 4096; at, blobs = {}, b''
    for m, data in head: at[m] = pos - base; c = chunk(m, data); blobs += c; pos += len(c)
    mcin = b''
    for c in cells: mcin += struct.pack('<4I', pos, 8 + len(c), 0, 0); pos += 8 + len(c)
    mhdr = struct.pack('<16I', 0, 72 - 8 + 0, at['MTEX'], at['MMDX'], at['MMID'], at['MWMO'], at['MWID'], at['MDDF'], at['MODF'], 0, at['MH2O'], 0, 0, 0, 0, 0)
    adt = chunk('MVER', struct.pack('<I', 18)) + chunk('MHDR', mhdr) + chunk('MCIN', mcin) + blobs + b''.join(chunk('MCNK', c) for c in cells)
    open(os.path.join(d, '%s_%d_%d.adt' % (MAP_NAME, TX, TY)), 'wb').write(adt)
    main_ = bytearray(64 * 64 * 8); struct.pack_into('<I', main_, (TY * 64 + TX) * 8, 1)
    open(os.path.join(d, MAP_NAME + '.wdt'), 'wb').write(chunk('MVER', struct.pack('<I', 18)) + chunk('MPHD', bytes(32)) + chunk('MAIN', bytes(main_)) + chunk('MWMO', b''))
    print('%d props of %d models, adt %d KB' % (len(things), len(names), len(adt) // 1024))
    for i, (x, y) in enumerate(COURSE): print('course %2d  (%4d,%4d) ground %.1f water %s' % (i, x, y, height(x, y), pond(x, y) < 1))
    preview(out, things)
    return names


def preview(out, things):
    import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
    g = np.linspace(-90, 90, 361); X, Y = np.meshgrid(g, g, indexing='ij'); H = height(X, Y)
    f, a = plt.subplots(1, 2, figsize=(17, 8))
    for q, v in zip(a, (H, slope(X, Y))):
        im = q.imshow(v, extent=(-90, 90, -90, 90), origin='lower', cmap='terrain' if v is H else 'magma', vmax=None if v is H else 2); f.colorbar(im, ax=q); q.invert_xaxis()
        q.contour(g, g, H, [WATER], colors='b'); q.plot([p[1] for p in COURSE], [p[0] for p in COURSE], 'r-o', ms=3)
    a[0].plot([p[2] for p in things], [p[1] for p in things], 'k.', ms=3)
    f.tight_layout(); f.savefig(os.path.join(out, 'preview.png'), dpi=60)


if __name__ == '__main__': main(sys.argv[1])
