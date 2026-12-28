"""Can a player walk into the war's buildings, and where is the hall? Floods the solid shells from level ground in front of the door.

    python walk_inside.py <staging folder> [out.png] [name...]

A body 1 yard wide and 2.4 high that climbs steps up to 0.9 yards and slopes up to 50 degrees. Prints what of the inside it reaches: the box
(ahead, side, floor heights) that goes into BUILDINGS' Hall, and how high the lowest place on the way is. The picture: grey solid ground
level walls, green reached outside, yellow reached under a roof.
"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..', '..')]
import build_go_vmo as V
from buildings import BUILDINGS
STEP, TALL, CLIMB = .4, 2.4, .9


def solid(path):
    r = V.read_collision(path); v, t = r[0], r[1]
    return np.array(v, float).reshape(-1, 3), np.array(t).reshape(-1, 3)


def walk(v, t):
    half = float(np.abs(v[:, :2]).max()) + 5; n = int(2 * half / STEP) + 1; X = np.arange(n) * STEP - half
    levels = [[[] for _ in range(n)] for _ in range(n)]        # (height, is a floor) of everything over each point, from below
    for a, b, c in v[t]:
        nz = np.cross(b - a, c - a); l = np.linalg.norm(nz)
        if l < 1e-9: continue
        flat = abs(nz[2]) / l
        if flat < .02: continue
        lo = np.minimum(np.minimum(a, b), c); hi = np.maximum(np.maximum(a, b), c)
        i0, i1 = np.searchsorted(X, lo[0]), np.searchsorted(X, hi[0]); j0, j1 = np.searchsorted(X, lo[1]), np.searchsorted(X, hi[1])
        d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        for i in range(i0, i1):
            for j in range(j0, j1):
                px, py = X[i] - a[0], X[j] - a[1]; u = (px * (c[1] - a[1]) - (c[0] - a[0]) * py) / d; w = ((b[0] - a[0]) * py - px * (b[1] - a[1])) / d
                if u >= -1e-6 and w >= -1e-6 and u + w <= 1 + 1e-6: levels[i][j].append((a[2] + u * (b[2] - a[2]) + w * (c[2] - a[2]), flat > .64))
    # walls: every steep triangle, as points half a step apart at the heights they reach
    wall = {}
    for a, b, c in v[t]:
        nz = np.cross(b - a, c - a); l = np.linalg.norm(nz)
        if l < 1e-9 or abs(nz[2]) / l > .64: continue
        m = int(max(np.linalg.norm(b - a), np.linalg.norm(c - a), np.linalg.norm(c - b)) / .3) + 1
        for p in range(m + 1):
            for q in range(m + 1 - p):
                pt = a + (b - a) * p / m + (c - a) * q / m
                wall.setdefault((int(round((pt[0] + half) / STEP)), int(round((pt[1] + half) / STEP))), []).append(pt[2])
    wall = {k: np.array(z) for k, z in wall.items()}
    def head(i, j, z): return min([h - z for h, _ in levels[i][j] if h > z + CLIMB] + [99])
    def free(i, j, z): 
        for di in (-1, 0, 1):
            for dj in (-1, 0, 1):
                w = wall.get((i + di, j + dj))
                if w is not None and ((w > z + CLIMB) & (w < z + TALL)).any(): return False
        return head(i, j, z) >= TALL
    ground = lambda i, j: [z for z, f in levels[i][j] if f and z > -.3] + [0.0]
    start = (n - 2, n // 2, 0.0); seen = {start[:2] + (0,): (0.0, 99)}; todo = [start]
    while todo:
        i, j, z = todo.pop()
        for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            a, b = i + di, j + dj
            if not (0 <= a < n and 0 <= b < n): continue
            up = [h for h in ground(a, b) if h <= z + CLIMB]
            if not up: continue
            h = max(up); k = (a, b, int(round(h)))
            if h < z - 3 or k in seen or not free(a, b, h): continue
            seen[k] = (h, head(a, b, h)); todo.append((a, b, h))
    return X, seen, wall, levels


if __name__ == '__main__':
    names = sys.argv[3:] or [b['key'] for b in BUILDINGS]; pics = []
    for name in names:
        v, t = solid(os.path.join(sys.argv[1], 'World', 'TanarisBG', 'War%sCol.m2' % name)); X, seen, wall, levels = walk(v, t); n = len(X); k = 4
        inside = [(X[i], X[j], h, r) for (i, j, _), (h, r) in seen.items() if r < 40]
        im = Image.new('RGB', (n * k, n * k + 16), (60, 60, 70)); d = ImageDraw.Draw(im)
        def dot(i, j, c): d.rectangle(((n - 1 - j) * k, (n - 1 - i) * k + 16, (n - 1 - j) * k + k - 1, (n - 1 - i) * k + k + 15), fill=c)
        for (i, j, _), (h, r) in seen.items(): dot(i, j, (40, 130, 60) if r > 40 else (min(255, 150 + int(h * 12)), 200, 40))
        for (i, j), w in wall.items():
            if 0 <= i < n and 0 <= j < n and ((w > .9) & (w < 2.4)).any(): dot(i, j, (210, 210, 210))
        d.text((3, 2), name + ' (front up)', fill='white'); pics.append(im)
        if inside:
            a = np.array(inside); print('%-9s inside %4.0f sq yd, ahead %.1f..%.1f side %.1f..%.1f floor %.1f..%.1f, lowest ceiling %.1f' % (name, len(a) * STEP * STEP, a[:, 0].min(), a[:, 0].max(), a[:, 1].min(), a[:, 1].max(), a[:, 2].min(), a[:, 2].max(), a[:, 3].min()))
            for f in sorted({int(round(z / 2)) for z in a[:, 2]}): s = a[np.round(a[:, 2] / 2) == f]; print('    floor about %3d: %4.0f sq yd, ahead %.1f..%.1f side %.1f..%.1f' % (f * 2, len(s) * STEP * STEP, s[:, 0].min(), s[:, 0].max(), s[:, 1].min(), s[:, 1].max()))
        else: print('%-9s cannot be entered' % name)
    if len(sys.argv) > 2:
        o = Image.new('RGB', (sum(p.width for p in pics), max(p.height for p in pics))); x = 0
        for p in pics: o.paste(p, (x, 0)); x += p.width
        o.save(sys.argv[2])
