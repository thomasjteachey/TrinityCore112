"""Mados battle wear: the pattern written once, as an expression graph.

build_battle_wear_shader.py turns it into the client's instruction table (BattleWearTable.inc), and
preview_battle_wear.py into GLSL for a picture without the client. Every node knows its type and
checks its operands, so a table that builds is type-correct SPIR-V by construction.
"""
import struct

DIM = {'f': 1, 'v2': 2, 'v3': 3, 'v4': 4}
VEC = {1: 'f', 2: 'v2', 3: 'v3', 4: 'v4'}
EXT = {'FAbs': 4, 'Floor': 8, 'Fract': 10, 'FMin': 37, 'FMax': 40, 'FClamp': 43, 'FMix': 46,
       'Step': 48, 'SmoothStep': 49, 'Length': 66, 'Normalize': 69}
OPS = {'FAdd': 129, 'FSub': 131, 'FMul': 133, 'FDiv': 136, 'FNegate': 127, 'VectorTimesScalar': 142,
       'Dot': 148, 'CompositeExtract': 81, 'CompositeConstruct': 80, 'Fwidth': 209}

_memo = {}


class N:
    """One value. kind: 'in' (an input by name), 'const', or an operation."""

    def __new__(cls, kind, type_, args=(), lit=()):
        key = (kind, type_, tuple(id(a) for a in args), tuple(lit))
        if key in _memo:
            return _memo[key]
        self = object.__new__(cls)
        self.kind, self.type, self.args, self.lit = kind, type_, tuple(args), tuple(lit)
        _memo[key] = self
        return self

    def __add__(a, b): return binary('FAdd', a, b)
    def __radd__(a, b): return binary('FAdd', b, a)
    def __sub__(a, b): return binary('FSub', a, b)
    def __rsub__(a, b): return binary('FSub', b, a)
    def __truediv__(a, b): return binary('FDiv', a, b)
    def __rtruediv__(a, b): return binary('FDiv', b, a)
    def __neg__(a): return N('FNegate', a.type, (a,))
    def __rmul__(a, b): return a * b

    def __mul__(a, b):
        b = lift(b)
        if a.type != 'f' and b.type == 'f':
            return N('VectorTimesScalar', a.type, (a, b))
        if a.type == 'f' and b.type != 'f':
            return N('VectorTimesScalar', b.type, (b, a))
        return binary('FMul', a, b)

    def __getattr__(self, name):
        if name.startswith('_') or any(c not in 'xyzw' for c in name):
            raise AttributeError(name)
        parts = ['xyzw'.index(c) for c in name]
        assert max(parts) < DIM[self.type], (name, self.type)
        if len(parts) == 1:
            return N('CompositeExtract', 'f', (self,), (parts[0],))
        return vec(*[N('CompositeExtract', 'f', (self,), (p,)) for p in parts])


def const(value):
    return N('const', 'f', (), (struct.unpack('<I', struct.pack('<f', float(value)))[0],))


def lift(x):
    return x if isinstance(x, N) else const(x)


def wide(x, type_):
    x = lift(x)
    if x.type == type_:
        return x
    assert x.type == 'f', (x.type, type_)
    return N('CompositeConstruct', type_, (x,) * DIM[type_])


def binary(op, a, b):
    a, b = lift(a), lift(b)
    type_ = a.type if DIM[a.type] >= DIM[b.type] else b.type
    return N(op, type_, (wide(a, type_), wide(b, type_)))


def vec(*parts):
    parts = [lift(p) for p in parts]
    assert all(p.type == 'f' for p in parts)
    return N('CompositeConstruct', VEC[len(parts)], parts)


def ext(name, *args, type_=None):
    args = [lift(a) for a in args]
    common = max((a.type for a in args), key=lambda t: DIM[t])
    return N(name, type_ or common, [wide(a, common) for a in args])


def fabs(a): return ext('FAbs', a)
def floor(a): return ext('Floor', a)
def fract(a): return ext('Fract', a)
def fmin(a, b): return ext('FMin', a, b)
def fmax(a, b): return ext('FMax', a, b)
def clamp(a, lo=0.0, hi=1.0): return ext('FClamp', a, lo, hi)
def mix(a, b, t): return ext('FMix', a, b, t)
def step(edge, a): return ext('Step', edge, a)
def smoothstep(lo, hi, a): return ext('SmoothStep', lo, hi, a)
def length(a): return ext('Length', a, type_='f')
def normalize(a): return ext('Normalize', a)
def fwidth(a): return N('Fwidth', a.type, (a,))
def dot(a, b): return N('Dot', 'f', (a, b))


def noise(p):
    """Value noise, 0..1, one cell a unit. The hash is Dave Hoskins' (MIT), eight corners in two vec4."""
    i, f = floor(p), fract(p)
    u = f * f * (3.0 - f * 2.0)
    a = fract(vec(i.x, i.x + 1.0, i.x, i.x + 1.0) * 0.1031)
    b = fract(vec(i.y, i.y, i.y + 1.0, i.y + 1.0) * 0.1031)

    def layer(z):
        c = fract(z * 0.1031)
        d = a * (c + 31.32) + b * (b + 31.32) + (a + 31.32) * c
        return fract((a + d + b + d) * (d + c))

    corners = mix(layer(i.z), layer(i.z + 1.0), u.z)
    sides = mix(vec(corners.x, corners.z), vec(corners.y, corners.w), u.x)
    return mix(sides.x, sides.y, u.y)


BASE = N('in', 'v4', (), ('base',))        # the texel the shader has just read
POSITION = N('in', 'v4', (), ('position',))  # bind pose, model space: x forward, z up
NORMAL = N('in', 'v4', (), ('normal',))
ROW = N('in', 'v4', (), ('row',))          # p[13], see BattleWear.hpp
MARKS = N('in', 'v4', (), ('marks',))      # p[1], the same: where the blood is and of what colour
INPUTS = [BASE, POSITION, NORMAL, ROW, MARKS]


def sixes(packed):
    """Four numbers of six bits each out of one float, 0..1."""
    whole = floor(packed / vec(262144.0, 4096.0, 64.0, 1.0))
    return (whole - floor(whole / 64.0) * 64.0) / 63.0


def wear(marks=True):
    """marks=False: as it was before the blood had a place and a colour, for the test."""
    row, position = ROW, POSITION.xyz
    normal = normalize(NORMAL.xyz + 1.0e-4)

    # What the client packed (UnitBattleWear.cpp Row()).
    blood = floor(row.x / 65536.0)
    rest = row.x - blood * 65536.0
    mud = floor(rest / 256.0)
    snow = (rest - mud * 256.0) / 255.0
    blood, mud = blood / 255.0, mud / 255.0
    share = floor(row.y / 65536.0)           # of the blood: how much of it is not red
    rest = row.y - share * 65536.0
    skull = floor(rest / 256.0)
    rest = rest - skull * 256.0
    skull = skull / 100.0
    kind = floor(rest / 64.0)                # 0 the body, 1 a helm or a shoulder piece, 2 something held
    seed = rest - kind * 64.0
    worn = step(0.5, kind)
    held = step(1.5, kind)

    q = position / row.w                     # 0 at the feet, 1 at the middle of the head, for every race
    offset = vec(seed * 7.13, seed * 3.71, seed * 5.27)
    size = fwidth(q)
    size = fmax(size.x, fmax(size.y, size.z))

    broad = noise(q * 8.5 + offset)
    runs = noise(q * vec(30.0, 30.0, 9.0) + offset)
    # The finest grain goes before it would shimmer.
    fine = mix(noise(q * 62.0 + offset), 0.5, smoothstep(0.25, 0.8, size * 62.0))
    soft = clamp(size * 14.0, 0.0, 0.12)

    # The face: a ball round the skull, its front half most of all.
    head = position - vec(row.z, 0.0, row.w)
    reach = length(head * vec(1.0, 1.0, 0.85))
    near = (1.0 - smoothstep(skull, skull * 1.35, reach)) * (1.0 - worn)
    face = near * smoothstep(skull * -0.35, skull * 0.2, head.x)

    # Where on the body the blood is: the front, the left, the back and the right of its legs, its trunk and its head.
    # On an item all twelve are the same.
    if marks:
        side = vec(position.x - row.z * q.z, position.y)
        part = side * side
        part = part / fmax(part.x + part.y, 1.0e-6)
        ahead, left = step(0.0, side.x), step(0.0, side.y)
        quarter = vec(part.x * ahead, part.y * left, part.x * (1.0 - ahead), part.y * (1.0 - left))
        low, middle, top = (dot(sixes(packed), quarter) for packed in (MARKS.x, MARKS.y, MARKS.w))
        blood = blood * mix(mix(low, middle, smoothstep(0.34, 0.60, q.z)), top, smoothstep(0.76, 0.98, q.z))

    # Blood: splashes that run down, most on the chest and the arms.
    high = (q.z - 0.68) / 0.36
    chest = (1.0 - clamp(high * high)) * (1.0 - worn)
    splash = broad * 0.46 + runs * 0.31 + fine * 0.23 + normal.x * 0.035 + chest * 0.055 - held * 0.02
    edge = mix(0.86, 0.57, smoothstep(0.0, 1.0, blood))
    wet = smoothstep(edge - soft, edge + 0.035 + soft, splash) * step(0.002, blood)
    thick = smoothstep(edge + 0.02, edge + 0.13, splash)
    wet = wet * (1.0 - face * 0.88) * (1.0 - near * 0.35)

    base = BASE.xyz
    stain = base * vec(0.52, 0.10, 0.08) + vec(0.085, 0.004, 0.003)
    clot = vec(0.155, 0.012, 0.009) * (0.65 + runs * 0.7)
    if marks:
        red = floor(MARKS.z / 65536.0)
        rest = MARKS.z - red * 65536.0
        green = floor(rest / 256.0)
        tint, share = vec(red, green, rest - green * 256.0) / 255.0, share / 255.0
        stain = mix(stain, base * (tint * 3.0 + 0.06) + tint * 0.5, share)
        clot = mix(clot, tint * (0.65 + runs * 0.7), share)
    colour = mix(base, mix(stain, clot, thick * 0.75), wet * 0.90)

    # Mud: caked on the feet, thinning to a ragged line, a few flecks above it.
    top = 0.05 + mud * 0.47
    ragged = q.z + (broad - 0.5) * 0.24 + (runs - 0.5) * 0.10 + (fine - 0.5) * 0.07
    caked = 1.0 - smoothstep(top * 0.45 - soft, top + soft, ragged)
    caked = smoothstep(0.12, 0.72, caked + (fine - 0.5) * 0.35)
    fleck = smoothstep(0.66, 0.74, fine * 0.78 + runs * 0.22) * (1.0 - smoothstep(top, top + 0.26, q.z))
    dirt = fmax(caked, fleck * 0.6) * smoothstep(0.0, 0.10, mud) * (1.0 - near) * (1.0 - worn)
    earth = vec(0.235, 0.165, 0.105) * (0.62 + broad * 0.42 + fine * 0.34)
    colour = mix(colour, earth + base * 0.10, dirt * 0.90)

    # Snow: what faces the sky on the shoulders, the head and the arms; not the face.
    sky = normal.z + (broad - 0.5) * 0.62 + (fine - 0.5) * 0.42
    level = mix(smoothstep(0.70, 0.80, q.z + (broad - 0.5) * 0.10), 1.0, worn) * (1.0 - held)
    brow = near * smoothstep(skull * -0.1, skull * 0.3, head.x) * (1.0 - smoothstep(skull * 0.30, skull * 0.62, head.z))
    cover = 1.10 - snow * 0.74
    white = smoothstep(cover - 0.06, cover + 0.26, sky) * level * (1.0 - brow) * step(0.002, snow)
    # Not whiter than this: the sun lights a texel well past its own colour, and the snow would lose its shape.
    flakes = vec(0.60, 0.65, 0.73) * (0.70 + fine * 0.36 + broad * 0.18) + base * 0.06
    colour = mix(colour, flakes, white * 0.92)

    return vec(colour.x, colour.y, colour.z, BASE.w)


def order(result):
    """Operations in the order they must run, constants and inputs left out."""
    seen, out = set(), []

    def visit(n):
        stack = [(n, False)]
        while stack:
            node, done = stack.pop()
            if done:
                out.append(node)
                continue
            if id(node) in seen:
                continue
            seen.add(id(node))
            stack.append((node, True))
            stack.extend((a, False) for a in reversed(node.args))
    visit(result)
    return ([n for n in out if n.kind == 'const'], [n for n in out if n.kind not in ('in', 'const')])


def glsl(result, function='wear'):
    """The same graph as a GLSL function: vec4 wear(vec4 base, vec4 position, vec4 normal, vec4 row, vec4 marks)."""
    consts, code = order(result)
    names = {id(n): n.lit[0] for n in INPUTS}
    for n in consts:
        names[id(n)] = '(%r)' % struct.unpack('<f', struct.pack('<I', n.lit[0]))[0]
    types = {'f': 'float', 'v2': 'vec2', 'v3': 'vec3', 'v4': 'vec4'}
    infix = {'FAdd': '+', 'FSub': '-', 'FMul': '*', 'FDiv': '/', 'VectorTimesScalar': '*'}
    call = {'FAbs': 'abs', 'Floor': 'floor', 'Fract': 'fract', 'FMin': 'min', 'FMax': 'max', 'FClamp': 'clamp',
            'FMix': 'mix', 'Step': 'step', 'SmoothStep': 'smoothstep', 'Length': 'length', 'Normalize': 'normalize',
            'Fwidth': 'fwidth', 'Dot': 'dot'}
    lines = ['vec4 %s(vec4 base, vec4 position, vec4 normal, vec4 row, vec4 marks) {' % function]
    for k, n in enumerate(code):
        a = [names[id(x)] for x in n.args]
        if n.kind in infix:
            text = '%s %s %s' % (a[0], infix[n.kind], a[1])
        elif n.kind == 'FNegate':
            text = '-' + a[0]
        elif n.kind == 'CompositeExtract':
            text = '%s.%s' % (a[0], 'xyzw'[n.lit[0]])
        elif n.kind == 'CompositeConstruct':
            text = '%s(%s)' % (types[n.type], ', '.join(a))
        else:
            text = '%s(%s)' % (call[n.kind], ', '.join(a))
        names[id(n)] = 't%d' % k
        lines.append('    %s t%d = %s;' % (types[n.type], k, text))
    lines.append('    return %s;\n}' % names[id(result)])
    return '\n'.join(lines)


if __name__ == '__main__':
    r = wear()
    c, o = order(r)
    print(len(c), 'constants,', len(o), 'operations')
