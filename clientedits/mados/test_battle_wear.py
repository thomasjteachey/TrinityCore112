"""Mados battle wear, without the client.

    python test_battle_wear.py [mados checkout] [client folder]

1. BattleWearTable.inc is what the pattern gives today.
2. The table run as the graphics card would: clean numbers leave the texel alone to the bit, each kind of
   wear lands where it should, faces keep their skin, the alpha never changes. With the blood everywhere and
   red it is what it was before blood had a place and a colour (bloodSpray off); with it in one place it stays
   there, and it takes the colour it is given.
3. Every translated model shader of the client folder patched the way BattleWear.hpp does it (a Python twin of
   that file: change both) and the result checked: types, order, names defined once, the interface, and that
   nothing but the texel's name changed in what was there. None of them reads the two rows the numbers are in.
"""
import math
import os
import re
import struct
import sys
import time
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_battle_wear_shader as build

MADOS = sys.argv[1] if len(sys.argv) > 1 else 'D:/mados-forever/wt-battle-wear'
CLIENT = sys.argv[2] if len(sys.argv) > 2 else 'C:/Projects/Gamedev/wow/clients/centurion-qa'
CONSTANTS, CODE, COUNT = build.table()
ROWS = (13, 1)      # Cmd::kWearRow, Cmd::kWearMarksRow
VALUE = 0x80000000


# ------------------------------------------------------------------ the table, run
def as_float(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


EVERYWHERE = [16777215.0, 16777215.0, 0.0, 16777215.0]


def run(base, place, normal, row, marks=EVERYWHERE, grain=0.002):
    values = [list(base), list(place), list(normal), list(row), list(marks)] + [[as_float(b)] for b in CONSTANTS]
    names = {v: k for k, v in build.EXT.items()}
    names_op = {v: k for k, v in build.OPS.items()}
    i = 0
    while i < len(CODE):
        n, op = CODE[i] >> 16, CODE[i] & 65535
        size = CODE[i + 1] + 1
        rest = CODE[i + 2:i + n]
        if op == build.EXT_INST:
            name, rest = names[rest[0]], rest[1:]
        else:
            name = names_op[op]
        a = [values[w & ~VALUE] if w & VALUE else w for w in rest]
        if name == 'FAdd': r = [x + y for x, y in zip(*a)]
        elif name == 'FSub': r = [x - y for x, y in zip(*a)]
        elif name == 'FMul': r = [x * y for x, y in zip(*a)]
        elif name == 'FDiv': r = [x / y if y else math.inf for x, y in zip(*a)]
        elif name == 'FNegate': r = [-x for x in a[0]]
        elif name == 'VectorTimesScalar': r = [x * a[1][0] for x in a[0]]
        elif name == 'Dot': r = [sum(x * y for x, y in zip(*a))]
        elif name == 'CompositeExtract': r = [a[0][a[1]]]
        elif name == 'CompositeConstruct': r = [x for part in a for x in part]
        elif name == 'Fwidth': r = [grain] * len(a[0])
        elif name == 'FAbs': r = [abs(x) for x in a[0]]
        elif name == 'Floor': r = [math.floor(x) for x in a[0]]
        elif name == 'Fract': r = [x - math.floor(x) for x in a[0]]
        elif name == 'FMin': r = [min(x, y) for x, y in zip(*a)]
        elif name == 'FMax': r = [max(x, y) for x, y in zip(*a)]
        elif name == 'FClamp': r = [min(max(x, y), z) for x, y, z in zip(*a)]
        elif name == 'FMix': r = [x * (1 - t) + y * t for x, y, t in zip(*a)]
        elif name == 'Step': r = [0.0 if x < e else 1.0 for e, x in zip(*a)]
        elif name == 'SmoothStep':
            r = []
            for lo, hi, x in zip(*a):
                assert lo < hi, 'smoothstep with its edges the wrong way round'
                t = min(max((x - lo) / (hi - lo), 0.0), 1.0)
                r.append(t * t * (3 - 2 * t))
        elif name == 'Length': r = [math.sqrt(sum(x * x for x in a[0]))]
        elif name == 'Normalize':
            size_ = math.sqrt(sum(x * x for x in a[0]))
            r = [x / size_ for x in a[0]]
        else: raise AssertionError(name)
        assert len(r) == size, (name, len(r), size)
        values.append(r)
        i += n
    return values[-1]


def row(blood=0.0, mud=0.0, snow=0.0, seed=5, kind=0, skull=0.14, forward=0.05, up=1.85):
    b, m, s = (int(round(v * 255)) for v in (blood, mud, snow))
    return [b * 65536 + m * 256 + s, seed + 64 * kind + 256 * round(skull * 100), forward, up]


def changed(points, normal, numbers, seeds=(1, 9, 23, 40)):
    """How far the texels of some points move on average, 0..1."""
    total = count = 0
    texel = [0.42, 0.44, 0.47, 0.73]
    for seed in seeds:
        r = row(seed=seed, **numbers)
        for p in points:
            out = run(texel, list(p) + [1.0], list(normal) + [1.0], r)
            assert out[3] == texel[3], 'the alpha changed'
            assert all(0.0 <= c <= 1.05 and math.isfinite(c) for c in out), out
            total += max(abs(x - y) for x, y in zip(out[:3], texel[:3]))
            count += 1
    return total / count


def check_pattern():
    patch = lambda z, x=0.12, d=0.05: [(x, -0.15 + d * k, z + 0.021 * j) for k in range(6) for j in range(3)]
    front, up = (1.0, 0.05, 0.02), (0.05, 0.02, 1.0)
    feet, shins, chest, shoulders = patch(0.05), patch(0.42), patch(1.25), patch(1.56)
    face = [(0.17, -0.06 + 0.03 * k, 1.78 + 0.03 * j) for k in range(5) for j in range(4)]
    crown = [(-0.02, -0.06 + 0.03 * k, 2.0) for k in range(5)]
    for points, normal in ((feet, front), (chest, front), (face, front), (crown, up)):
        assert changed(points, normal, {}) == 0.0, 'a clean character must keep its texel'
    full = {'blood': 1.0}
    print('blood  chest %.3f face %.3f' % (changed(chest, front, full), changed(face, front, full)))
    assert changed(chest, front, full) > 0.12
    assert changed(face, front, full) < 0.035
    assert changed(chest, front, {'blood': 0.5}) < changed(chest, front, full)
    print('mud    feet %.3f shins %.3f chest %.3f' % tuple(changed(p, front, {'mud': 1.0}) for p in (feet, shins, chest)))
    assert changed(feet, front, {'mud': 1.0}) > 0.12
    assert changed(shins, front, {'mud': 1.0}) > changed(shins, front, {'mud': 0.3})
    assert changed(chest, front, {'mud': 1.0}) < 0.03
    print('snow   shoulders %.3f crown %.3f face %.3f chest %.3f feet %.3f' % (
        changed(shoulders, up, {'snow': 1.0}), changed(crown, up, {'snow': 1.0}), changed(face, front, {'snow': 1.0}),
        changed(chest, front, {'snow': 1.0}), changed(feet, up, {'snow': 1.0})))
    assert changed(shoulders, up, {'snow': 1.0}) > 0.18 and changed(crown, up, {'snow': 1.0}) > 0.18
    assert changed(face, front, {'snow': 1.0}) < 0.03 and changed(feet, up, {'snow': 1.0}) < 0.02
    # A weapon takes blood only, a shoulder piece no mud.
    assert changed(chest, up, {'mud': 1.0, 'snow': 1.0, 'kind': 2}) < 0.02
    assert changed(feet, front, {'mud': 1.0, 'kind': 1}) < 0.02
    assert changed(feet, up, {'snow': 1.0, 'kind': 1}) > 0.2


def sixes(front, left, behind, right):
    return float(sum(int(round(v * 63)) << s for v, s in ((front, 18), (left, 12), (behind, 6), (right, 0))))


def check_marks():
    # The graph without places and colours, as it was live before the spray.
    from battle_wear_pattern import wear
    global CONSTANTS, CODE
    now = CONSTANTS, CODE
    today = build.table(wear(marks=False))[:2]
    points = [(0.15 * math.cos(a), 0.22 * math.sin(a), 0.07 + 0.1 * k) for k in range(20) for a in (0.3, 1.4, 2.5, 3.9, 5.6)]
    most = 0.0
    for blood in (0.15, 0.4, 0.75, 1.0):
        for place in points:
            r = row(blood=blood, mud=0.3, snow=0.4)
            a = run([0.42, 0.44, 0.47, 0.73], [*place, 1.0], [0.8, 0.3, 0.4, 1.0], r)
            CONSTANTS, CODE = today
            b = run([0.42, 0.44, 0.47, 0.73], [*place, 1.0], [0.8, 0.3, 0.4, 1.0], r)
            CONSTANTS, CODE = now
            most = max(most, max(abs(x - y) for x, y in zip(a, b)))
    assert most < 1.0e-5, 'red blood everywhere is not what it was: %g' % most

    def stained(points, normal, marks, tint=0, share=0):
        out = []
        for seed in range(0, 64, 3):
            r = row(blood=1.0, seed=seed)
            r[1] += 65536 * share
            m = [marks[0], marks[1], float(tint), marks[2]]
            out += [run([0.42, 0.44, 0.47, 0.73], [*p, 1.0], [*normal, 1.0], r, m) for p in points]
        return out

    def much(texels):
        return sum(max(abs(x - y) for x, y in zip(t[:3], (0.42, 0.44, 0.47))) for t in texels) / len(texels)

    grid = [(d * 0.03 - 0.06, k * 0.025) for d in range(5) for k in range(5)]
    chest = [(0.16, d, 1.15 + k) for d, k in grid]
    back = [(-0.16, d, 1.15 + k) for d, k in grid]
    left = [(0.0, 0.35 + d, 1.35 + k) for d, k in grid]
    legs = [(0.12, d, 0.45 + k) for d, k in grid]
    front_only = [sixes(0, 0, 0, 0), sixes(1, 0, 0, 0), sixes(0, 0, 0, 0)]
    a = [much(stained(p, n, front_only)) for p, n in ((chest, (1.0, 0.0, 0.1)), (back, (-1.0, 0.0, 0.1)), (left, (0.0, 1.0, 0.1)), (legs, (1.0, 0.0, 0.1)))]
    print('marks  on the chest only: chest %.3f back %.3f left arm %.3f legs %.3f' % tuple(a))
    assert a[0] > 0.12 and max(a[1:]) < 0.012, a
    legs_only = [sixes(1, 1, 1, 1), sixes(0, 0, 0, 0), sixes(0, 0, 0, 0)]
    assert much(stained(legs, (1.0, 0.0, 0.1), legs_only)) > 0.06 and much(stained(chest, (1.0, 0.0, 0.1), legs_only)) < 0.012
    everywhere = [sixes(1, 1, 1, 1)] * 3
    for name, tint, strong in (('green', (22, 38, 5), 1), ('blue', (5, 13, 42), 2)):
        texels = [t for t in stained(chest, (1.0, 0.0, 0.1), everywhere, tint[0] << 16 | tint[1] << 8 | tint[2], 255)
                  if max(abs(x - y) for x, y in zip(t[:3], (0.42, 0.44, 0.47))) > 0.2]
        assert texels and all(max(t[:3]) == t[strong] for t in texels), name
    print('marks  red and everywhere as before (%.1e), green and blue keep their colour' % most)


# ------------------------------------------------------------------ the twin of BattleWear.hpp
GLSL = struct.unpack('<4I', b'GLSL.std.450'.ljust(16, b'\0'))


def walk(code, at=5, end=None):
    end = len(code) if end is None else end
    while at < end:
        yield at, code[at] & 65535, code[at] >> 16
        at += code[at] >> 16


class Module:
    def __init__(self, code):
        self.code = code
        self.glsl = self.number = self.integer = self.entry = self.entry_at = 0
        self.annotations = self.functions = 0
        self.vec, self.pointer = [0, 0, 0], {1: 0, 2: 0, 3: 0}
        self.sound = False
        for i, op, n in walk(code):
            if op == 11 and tuple(code[i + 2:i + n]) == GLSL: self.glsl = code[i + 1]
            if op == 15:
                if self.entry_at: return
                self.entry_at, self.entry = i, code[i + 2]
            if op in (71, 72) and not self.annotations: self.annotations = i
            if op == 22 and code[i + 2] == 32: self.number = code[i + 1]
            if op == 21 and code[i + 2] == 32 and not self.integer: self.integer = code[i + 1]
            if op == 23 and code[i + 2] == self.number and 2 <= code[i + 3] <= 4: self.vec[code[i + 3] - 2] = code[i + 1]
            if op == 32 and self.vec[2] and code[i + 3] == self.vec[2] and code[i + 2] in self.pointer:
                self.pointer[code[i + 2]] = code[i + 1]
            if op == 54 and not self.functions: self.functions = i
        self.sound = bool(self.entry_at and self.functions > self.annotations > self.entry_at and self.number and self.vec[2])

    def find(self, decoration, value, set_, storage):
        code, named, in_set = self.code, set(), set()
        for i, op, n in walk(code, self.annotations, self.functions):
            if op == 71 and n == 4 and code[i + 2] == decoration and code[i + 3] == value: named.add(code[i + 1])
            if op == 71 and n == 4 and code[i + 2] == 34 and code[i + 3] == set_: in_set.add(code[i + 1])
            if op == 59 and code[i + 3] == storage and code[i + 2] in named and (decoration != 33 or code[i + 2] in in_set):
                return code[i + 2]
        return 0

    def type_of(self, variable):
        return next((self.code[i + 1] for i, op, n in walk(self.code, self.annotations, self.functions)
                     if op == 59 and self.code[i + 2] == variable), 0)


class Writer:
    def __init__(self, code):
        self.code, self.out, self.cursor, self.next = code, [], 0, code[3]

    def id(self):
        self.next += 1
        return self.next - 1

    def copy(self, end):
        self.out += self.code[self.cursor:end]
        self.cursor = end

    def emit(self, op, *args):
        self.out += [(len(args) + 1) << 16 | op, *args]

    def interface(self, at, *variables):
        self.copy(at)
        start = len(self.out)
        self.copy(at + (self.code[at] >> 16))
        self.out += variables
        self.out[start] += 2 << 16

    def finish(self):
        self.copy(len(self.code))
        self.out[3] = self.next
        return self.out


def patch_vertex(code):
    m = Module(code)
    if not m.sound or not m.pointer[1]: return None
    place, normal = m.find(30, 0, 0, 1), m.find(30, 1, 0, 1)
    if not place or not normal or m.type_of(place) != m.pointer[1] or m.type_of(normal) != m.pointer[1]: return None
    if m.find(30, 11, 0, 3) or m.find(30, 12, 0, 3): return None
    at, inside, labelled = 0, False, False
    for i, op, n in walk(code, m.functions):
        if op == 54: inside = code[i + 2] == m.entry
        elif inside and labelled and op != 59:
            at = i
            break
        elif inside and op == 248: labelled = True
    if not at: return None
    w = Writer(code)
    a, b = w.id(), w.id()
    w.interface(m.entry_at, a, b)
    w.copy(m.annotations)
    w.emit(71, a, 30, 11)
    w.emit(71, b, 30, 12)
    w.copy(m.functions)
    pointer = m.pointer[3]
    if not pointer:
        pointer = w.id()
        w.emit(32, pointer, 3, m.vec[2])
    w.emit(59, pointer, a, 3)
    w.emit(59, pointer, b, 3)
    w.copy(at)
    c, d = w.id(), w.id()
    w.emit(61, m.vec[2], c, place)
    w.emit(61, m.vec[2], d, normal)
    w.emit(62, a, c)
    w.emit(62, b, d)
    return w.finish()


def patch_pixel(code):
    m = Module(code)
    if not m.sound or not m.glsl or not m.integer: return None
    texture, rows = m.find(33, 0, 0, 0), m.find(33, 0, 1, 2)
    if not texture or not rows or m.find(30, 11, 0, 1) or m.find(30, 12, 0, 1): return None
    loaded, sample = set(), 0
    for i, op, n in walk(code, m.functions):
        if op == 61 and code[i + 3] == texture: loaded.add(code[i + 2])
        if op == 87 and code[i + 3] in loaded:
            if sample or code[i + 1] != m.vec[2]: return None
            sample = i
    if not sample: return None
    w = Writer(code)
    a, b = w.id(), w.id()
    w.interface(m.entry_at, a, b)
    w.copy(m.annotations)
    w.emit(71, a, 30, 11)
    w.emit(71, b, 30, 12)
    w.copy(m.functions)
    types = [m.number] + m.vec
    for k in (1, 2, 3):
        if not types[k]:
            types[k] = w.id()
            w.emit(23, types[k], m.number, k + 1)
    pointer = dict(m.pointer)
    for storage in (1, 2):
        if not pointer[storage]:
            pointer[storage] = w.id()
            w.emit(32, pointer[storage], storage, m.vec[2])
    w.emit(59, pointer[1], a, 1)
    w.emit(59, pointer[1], b, 1)
    first, row_, marks = w.id(), w.id(), w.id()
    w.emit(43, m.integer, first, 0)
    w.emit(43, m.integer, row_, 13)
    w.emit(43, m.integer, marks, 1)
    value = [0] * 5
    for bits in CONSTANTS:
        value.append(w.id())
        w.emit(43, m.number, value[-1], bits)
    texel = code[sample + 2]
    w.copy(sample)
    renamed = len(w.out) + 2
    w.copy(sample + (code[sample] >> 16))
    value[0] = w.out[renamed] = w.id()
    chain, second = w.id(), w.id()
    value[1:5] = [w.id(), w.id(), w.id(), w.id()]
    w.emit(61, m.vec[2], value[1], a)
    w.emit(61, m.vec[2], value[2], b)
    w.emit(65, pointer[2], chain, rows, first, row_)
    w.emit(61, m.vec[2], value[3], chain)
    w.emit(65, pointer[2], second, rows, first, marks)
    w.emit(61, m.vec[2], value[4], second)
    i = 0
    while i < len(CODE):
        op, n = CODE[i] & 65535, CODE[i] >> 16
        result = texel if i + n >= len(CODE) else w.id()
        operands = [value[x & ~VALUE] if x & VALUE else x for x in CODE[i + 2:i + n]]
        w.emit(op, types[CODE[i + 1]], result, *([m.glsl] if op == 12 else []), *operands)
        value.append(result)
        i += n
    return w.finish()


# ------------------------------------------------------------------ checking what came out
RESULT_TYPED = {12, 41, 42, 43, 44, 46, 54, 55, 57, 59, 61, 65, 79, 80, 81, 82, 84, *range(87, 104), *range(109, 210), 245}
RESULT_ONLY = {11, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 33, 248, 7}


def instructions(code):
    return [(op, tuple(code[i + 1:i + n])) for i, op, n in walk(code)]


def check(old, new, texel):
    """texel: the name the worn texel took over from the module's own read (0 in a vertex module)."""
    size, kind, seen, unique, variables = {}, {}, set(), set(), {}
    interface = ()
    for op, a in instructions(new):
        result = a[1] if op in RESULT_TYPED else a[0] if op in RESULT_ONLY else None
        if result is not None:
            assert result < new[3], 'an id beyond the bound'
            assert result not in seen, 'id %d defined twice' % result
            seen.add(result)
        if op in RESULT_TYPED: kind[result] = a[0]
        if op in (19, 20, 21, 22, 23, 24, 25, 26, 27):
            assert (op, a[1:]) not in unique, 'a type declared twice'
            unique.add((op, a[1:]))
        if op == 22: size[a[0]] = 1
        if op == 23: size[a[0]] = a[2]
        if op == 59: variables[a[1]] = a[2]
        if op == 15: interface = a[2:]
        if op == 62: assert a[0] in seen and a[1] in seen
        # What was added is held to every rule; what was there is the translator's business.
        if result is None or (result < old[3] and result != texel): continue
        if op in (61, 65, 87): assert all(x in seen for x in a[2:4 if op == 87 else None])
        if op in (129, 131, 133, 136): assert kind[a[2]] == kind[a[3]] == a[0]
        if op in (127, 209): assert kind[a[2]] == a[0]
        if op == 142: assert kind[a[2]] == a[0] and size[kind[a[3]]] == 1
        if op == 81: assert size[a[0]] == 1 and a[3] < size[kind[a[2]]]
        if op == 80: assert sum(size[kind[x]] for x in a[2:]) == size[a[0]]
        if op == 12: assert all(kind[x] == a[0] or a[3] == 66 for x in a[4:])
    new_variables = [v for v in variables if v >= old[3]]
    assert len(new_variables) == 2 and all(v in interface for v in new_variables) and len(set(interface)) == len(interface)
    # Everything that was there is there still, in order.
    before, k = instructions(old), 0
    for op, a in instructions(new):
        if k == len(before): break
        o, b = before[k]
        if (op, a) == (o, b) or (op == 15 == o and a[:len(b)] == b) or (op == 87 == o and a[0] == b[0] and a[2:] == b[2:]): k += 1
    assert k == len(before), 'instruction %d of the module is gone' % k


def texel_of(code):
    m, loaded = Module(code), set()
    texture = m.find(33, 0, 0, 0)
    for i, op, n in walk(code, m.functions):
        if op == 61 and code[i + 3] == texture: loaded.add(code[i + 2])
        if op == 87 and code[i + 3] in loaded: return code[i + 2]


def rows_read(code):
    m = Module(code)
    rows = m.find(33, 0, 1, 2)
    number = {code[i + 2]: code[i + 3] for i, op, n in walk(code) if op == 43 and n == 4}
    return {number.get(code[i + 5], -1) for i, op, n in walk(code, m.functions) if op in (65, 66) and code[i + 3] == rows and n > 5}


def model_modules():
    root = CLIENT + '/Vulkan/shaders/translated/'
    wanted, record, names = {}, None, []
    for line in open(root + 'manifest.txt', encoding='utf8', errors='replace'):
        w = line.split('#')[0].split()
        if not w: continue
        if w[0] == 'record': record = w[1]
        elif w[0] == 'name' and record and re.match(r'(Combiners_|Diffuse_)', w[1]): wanted[record] = True
    out = []
    for stage in ('vertex', 'pixel'):
        for name in os.listdir(root + stage):
            if name.split('.')[0] in wanted and not any(x in name for x in ('.shadow', 'gpus', 'gpul', '.inst', '.gpu.', 'wind')):
                out.append(root + stage + '/' + name)
    return out


def patch_file(path):
    data = open(path, 'rb').read()
    code = list(struct.unpack('<%dI' % (len(data) // 4), data))
    pixel = '/pixel/' in path
    new = (patch_pixel if pixel else patch_vertex)(code)
    if new is None: return pixel, False, None
    if pixel and rows_read(code) & set(ROWS): return pixel, True, '%s reads a row of the wear' % os.path.basename(path)
    try:
        check(code, new, texel_of(code) if pixel else 0)
    except (AssertionError, KeyError) as error:
        return pixel, True, '%s: %s %r' % (os.path.basename(path), type(error).__name__, error.args)
    return pixel, True, None


if __name__ == '__main__':
    start = time.time()
    written = open(os.path.join(MADOS, build.TABLE), newline='').read().replace('\r\n', '\n')
    assert written == build.text(), 'BattleWearTable.inc is stale: run build_battle_wear_shader.py'
    print('table: %d constants, %d instructions, as the pattern gives it' % (len(CONSTANTS), COUNT))
    check_pattern()
    check_marks()
    files = model_modules()
    counts, wrong = {}, []
    with ProcessPoolExecutor(4) as pool:
        for pixel, patched, error in pool.map(patch_file, files, chunksize=40):
            key = ('pixel' if pixel else 'vertex', 'patched' if patched else 'left alone')
            counts[key] = counts.get(key, 0) + 1
            if error: wrong.append(error)
    print('modules:', ', '.join('%s %s %d' % (k[0], k[1], v) for k, v in sorted(counts.items())))
    assert not wrong, '%d broken, first: %s' % (len(wrong), wrong[0])
    assert not counts.get(('pixel', 'left alone')), 'every pixel module has the one read of texture 0'
    print('PASS in %.0f s' % (time.time() - start))
