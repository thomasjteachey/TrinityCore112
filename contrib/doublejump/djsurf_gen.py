#!/usr/bin/env python3
"""Build a double-jump legit-surface file (<map>.djs) from a map's navmesh.

    python3 djsurf_gen.py --mmaps <data>/mmaps --map 489 --out out/ [--png]

What counts as legit ground (reachable WITHOUT a double jump):
  1. navmesh polygons connected (Detour poly neighbours) to the largest island
     or to a configured seed point (graveyards, flag rooms, ...);
  2. any other island one ordinary move away from a legit one:
       - jump up:  up to JUMP_UP higher, within JUMP_REACH sideways;
       - drop:     any height lower, within the horizontal distance a running
                   jump covers while falling that far (RUN_SPEED * SPEED_FACTOR);
     repeated to a fixed point;
  3. overrides in djsurf_overrides.json force boxes legit / prohibited
     (misclassified terrain, existing exploits).
Islands never reached = prohibited (roofs, wall tops, out of bounds).
Ground with no navmesh at all = unclassified = not legit at runtime.

Big maps (--tiled, the default for the continents 0, 1, 530 and 571) run the
same rule tile by tile in djsurf_tiled.cpp (built here with g++ on first use)
and write the tiled DJS2 format; see that file's header for the differences
(islands joined across tiles, moves start at island edges). --png then writes an
overview (1 px = 4 cells) plus full-resolution crops, coloured by the TOP
surface (green legit, amber a prohibited roof over legit ground, red nothing
legit, black no navmesh), from the map's "crops" in
djsurf_overrides.json (or --crop NAME X0 Y0 X1 Y1), north (+x) up, west (+y) left.

Override boxes: "legit" and "forbid" (alias "prohibit"). A seed inside a forbid
box is dropped, so a box also takes back a seed on a roof.

Output format and the runtime rule: src/server/game/Movement/DoubleJumpSurface.h
(the DLL carries an identical copy). --png writes a top-down debug image:
green = legit, red = prohibited navmesh, black = no navmesh.
"""
import argparse, glob, json, math, os, struct, subprocess, sys, time, zlib
from collections import defaultdict

CELL = 1.0                 # yd
JUMP_SPEED = 7.95577
GRAVITY = 19.29110527
APEX = JUMP_SPEED ** 2 / (2 * GRAVITY)          # 1.64 yd
T_UP = JUMP_SPEED / GRAVITY                     # 0.41 s
RUN_SPEED = 7.0
SPEED_FACTOR = 1.3         # ordinary speed buffs (Aspect of the Cheetah, ...)
JUMP_UP = 1.75             # yd a normal jump climbs onto
JUMP_REACH = 2.0           # yd sideways for a jump-up. 4 chained small islands up the
                           # steep no-navmesh strips around WSG and climbed out of bounds.
MAX_REACH = 16.0           # cap on any drop reach
DEDUPE_Z = 0.25

KEEP_STEEP = False         # --keep-steep: treat 55-70 degree navmesh as walkable (before 2026-12-04)

MMAP_MAGIC = 0x4D4D4150
DT_MAGIC = ord('D') << 24 | ord('N') << 16 | ord('A') << 8 | ord('V')


def align4(n):
    return (n + 3) & ~3


def read_tile(path):
    """-> list of polys: (verts[(x,y,z) WoW], tris[((x,y,z),...)], neighbour local idx list)."""
    b = open(path, 'rb').read()
    magic, dtver, mver, size, liq = struct.unpack_from('<4I B', b, 0)
    if magic != MMAP_MAGIC:
        raise ValueError(f'{path}: not an mmtile')
    o = 20
    h = struct.unpack_from('<6i 9i 3f 3f 3f f', b, o)
    (dmagic, dversion, tx, ty, layer, userid, polyCount, vertCount, maxLink,
     detailMeshCount, detailVertCount, detailTriCount, bvNodeCount, offMeshCount,
     offMeshBase) = h[:15]
    if dmagic != DT_MAGIC:
        raise ValueError(f'{path}: bad Detour magic')
    p = o + align4(100)
    rverts = struct.unpack_from(f'<{vertCount * 3}f', b, p)
    p += align4(12 * vertCount)
    polys_raw = []
    for i in range(polyCount):
        fl, *rest = struct.unpack_from('<I6H6HHBB', b, p + 32 * i)
        pv = rest[0:6]
        nei = rest[6:12]
        flags, vc, at = rest[12], rest[13], rest[14]
        polys_raw.append((pv[:vc], nei[:vc], flags, at))
    p += align4(32 * polyCount)
    p += align4(16 * maxLink)                       # dtLink, DT_POLYREF64
    dmeshes = [struct.unpack_from('<IIBB', b, p + 12 * i) for i in range(detailMeshCount)]
    p += align4(12 * detailMeshCount)
    dverts = struct.unpack_from(f'<{detailVertCount * 3}f', b, p)
    p += align4(12 * detailVertCount)
    dtris = b[p:p + 4 * detailTriCount]

    def wow(rx, ry, rz):          # recast (y, z, x) -> WoW (x, y, z)
        return (rz, rx, ry)

    def pv_(i):
        return wow(*rverts[3 * i:3 * i + 3])

    out = []
    for i, (pv, nei, flags, at) in enumerate(polys_raw):
        ptype = at >> 6
        # off-mesh connection, or steep ground (55-70 degrees, NAV_AREA_GROUND_STEEP
        # = 10): the mmaps generator keeps that for creatures in combat; players
        # slide off it, and kept it carries the flood up every mountainside.
        if ptype == 1 or not pv or (not KEEP_STEEP and (at & 0x3F) == 10):
            out.append(None)
            continue
        verts = [pv_(v) for v in pv]
        tris = []
        if i < len(dmeshes):
            vb, tb, dvc, dtc = dmeshes[i]
            for t in range(dtc):
                idx = dtris[4 * (tb + t):4 * (tb + t) + 3]
                tri = []
                for k in idx:
                    if k < len(pv):
                        tri.append(verts[k])
                    else:
                        j = vb + (k - len(pv))
                        tri.append(wow(*dverts[3 * j:3 * j + 3]))
                tris.append(tuple(tri))
        if not tris:                                # fan the polygon
            tris = [(verts[0], verts[k], verts[k + 1]) for k in range(1, len(verts) - 1)]
        nb = [n - 1 for n in nei if n and not (n & 0x8000)]
        out.append((verts, tris, nb))
    return out


def raster_tri(tri, emit):
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = tri
    det = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
    if abs(det) < 1e-9:
        return
    x0, x1 = min(ax, bx, cx), max(ax, bx, cx)
    y0, y1 = min(ay, by, cy), max(ay, by, cy)
    hit = False
    for gx in range(math.floor(x0 / CELL), math.floor(x1 / CELL) + 1):
        px = (gx + 0.5) * CELL
        for gy in range(math.floor(y0 / CELL), math.floor(y1 / CELL) + 1):
            py = (gy + 0.5) * CELL
            l1 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / det
            l2 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / det
            l3 = 1 - l1 - l2
            if l1 >= -1e-6 and l2 >= -1e-6 and l3 >= -1e-6:
                emit(gx, gy, l1 * az + l2 * bz + l3 * cz)
                hit = True
    if not hit:                                     # sliver: keep its centroid
        mx, my, mz = (ax + bx + cx) / 3, (ay + by + cy) / 3, (az + bz + cz) / 3
        emit(math.floor(mx / CELL), math.floor(my / CELL), mz)


def drop_reach(h):
    return min(MAX_REACH, RUN_SPEED * SPEED_FACTOR * (T_UP + math.sqrt(2 * (APEX + h) / GRAVITY)))


TILED_MAPS = {0, 1, 530, 571}
HERE = os.path.dirname(os.path.abspath(__file__))


def in_box6(b, x, y, z):
    return (min(b[0], b[3]) <= x <= max(b[0], b[3]) and min(b[1], b[4]) <= y <= max(b[1], b[4])
            and min(b[2], b[5]) <= z <= max(b[2], b[5]))


def write_palette_png(path, w, h, rows):
    """rows: bytes of w*h class indices (0 none, 1 legit, 2 prohibited, 3 both)."""
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    pal = b'\x00\x00\x00' b'\x30\xc0\x40' b'\xd0\x20\x20' b'\xd0\xa0\x20'
    comp = zlib.compressobj(6)
    parts = []
    for r in range(h):
        parts.append(comp.compress(b'\0' + rows[r * w:(r + 1) * w]))
    parts.append(comp.flush())
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0)) +
                chunk(b'PLTE', pal) + chunk(b'IDAT', b''.join(parts)) + chunk(b'IEND', b''))


def header_dir():
    for d in (HERE, os.path.join(HERE, '..', '..', 'src', 'server', 'game', 'Movement')):
        if os.path.exists(os.path.join(d, 'DoubleJumpSurface.h')):
            return os.path.abspath(d)
    sys.exit('DoubleJumpSurface.h not found next to this script or in the source tree')


def run_tiled(a, cfg, seeds, boxes):
    src = os.path.join(HERE, 'djsurf_tiled.cpp')
    hdr = header_dir()
    exe = os.path.join(a.out, 'djsurf_tiled')
    newest = max(os.path.getmtime(src), os.path.getmtime(os.path.join(hdr, 'DoubleJumpSurface.h')))
    if not os.path.exists(exe) or os.path.getmtime(exe) < newest:
        print(f'building {exe}')
        subprocess.run(['g++', '-O2', '-std=c++17', '-Wall', '-I', hdr, src, '-o', exe], check=True)
    sp = os.path.join(a.out, f'{a.map:03d}_seeds.txt')
    bp = os.path.join(a.out, f'{a.map:03d}_boxes.txt')
    with open(sp, 'w') as f:
        for x, y, z in seeds:
            f.write(f'{x} {y} {z}\n')
    with open(bp, 'w') as f:
        for kind, b in boxes:
            f.write(kind + ' ' + ' '.join(str(v) for v in b) + '\n')
    cmd = [exe] + (['--keep-steep'] if a.keep_steep else []) +           (['--max-slope', str(a.max_slope)] if a.max_slope else []) + ['--mmaps', a.mmaps, '--map', str(a.map), '--out', a.out, '--seeds', sp, '--boxes', bp]
    crops = dict(cfg.get('crops', {}))
    for name, x0, y0, x1, y1 in (a.crop or []):
        crops[name] = [float(x0), float(y0), float(x1), float(y1)]
    if a.png:
        for name, (x0, y0, x1, y1) in crops.items():
            cmd += ['--crop', name, str(x0), str(y0), str(x1), str(y1)]
    else:
        cmd += ['--overview-scale', '64']
    subprocess.run(cmd, check=True)
    for cls in sorted(glob.glob(os.path.join(a.out, f'{a.map:03d}_*.cls'))):
        if a.png:
            d = open(cls, 'rb').read()
            assert d[:4] == b'DJC1', cls
            w, h = struct.unpack_from('<2I', d, 4)
            x0, y0, x1, y1 = struct.unpack_from('<4d', d, 12)
            png = cls[:-4] + '.png'
            write_palette_png(png, w, h, d[44:44 + w * h])
            print(f'  {png}: {w}x{h}, x {x0:.0f}..{x1:.0f} (bottom..top), y {y0:.0f}..{y1:.0f} (right..left)')
        os.remove(cls)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mmaps', required=True)
    ap.add_argument('--map', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--overrides', default=os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                         'djsurf_overrides.json'))
    ap.add_argument('--png', action='store_true')
    ap.add_argument('--report', action='store_true', help='list double-jump-reachable prohibited / shortcut spots')
    ap.add_argument('--seeds', help='extra seeds from djsurf_seeds.py ({map: [[x, y, z], ...]})')
    ap.add_argument('--tiled', action='store_true', help='tile-by-tile DJS2 (default for continents)')
    ap.add_argument('--flat', action='store_true', help='force the flat DJS1 path')
    ap.add_argument('--keep-steep', action='store_true',
                    help='count steep (55-70 degree, creature-only) navmesh as walkable ground')
    ap.add_argument('--max-slope', type=float, default=0,
                    help='tiled: drop navmesh polygons mostly steeper than this many degrees')
    ap.add_argument('--crop', nargs=5, action='append', metavar=('NAME', 'X0', 'Y0', 'X1', 'Y1'),
                    help='tiled --png: extra full-resolution crop')
    a = ap.parse_args()
    global KEEP_STEEP
    KEEP_STEEP = a.keep_steep

    cfg = {}
    if os.path.exists(a.overrides):
        cfg = json.load(open(a.overrides)).get(str(a.map), {})
    seeds = list(cfg.get('seeds', []))
    if a.seeds:
        seeds += json.load(open(a.seeds)).get(str(a.map), [])
    forbid = cfg.get('forbid', []) + cfg.get('prohibit', [])
    kept = [s for s in seeds if not any(in_box6(b, *s) for b in forbid)]
    if len(kept) != len(seeds):
        print(f'  {len(seeds) - len(kept)} seeds dropped by forbid/prohibit boxes')
    seeds = kept

    if (a.tiled or a.map in TILED_MAPS) and not a.flat:
        os.makedirs(a.out, exist_ok=True)
        boxes = [('legit', b) for b in cfg.get('legit', [])] + [('forbid', b) for b in forbid]
        run_tiled(a, cfg, seeds, boxes)
        return

    tiles = sorted(glob.glob(os.path.join(a.mmaps, f'{a.map:03d}????.mmtile')))
    if not tiles:
        sys.exit(f'no tiles for map {a.map} in {a.mmaps}')

    # Union-find over polys, keyed (tile index, poly index).
    parent = {}

    def find(k):
        while parent[k] != k:
            parent[k] = parent[parent[k]]
            k = parent[k]
        return k

    def union(x, y):
        rx, ry = find(x), find(y)
        if rx != ry:
            parent[ry] = rx

    polys = {}
    for ti, path in enumerate(tiles):
        for pi, poly in enumerate(read_tile(path)):
            if poly is None:
                continue
            k = (ti, pi)
            polys[k] = poly
            parent[k] = k
    for k, (verts, tris, nb) in polys.items():
        for n in nb:
            nk = (k[0], n)
            if nk in polys:
                union(k, nk)

    # Rasterise: samples[cell] = list of (z, poly key)
    samples = defaultdict(list)
    for k, (verts, tris, nb) in polys.items():
        def emit(gx, gy, z, k=k):
            samples[(gx, gy)].append((z, k))
        for t in tris:
            raster_tri(t, emit)

    # Islands (components) and their samples.
    comp_samples = defaultdict(list)          # root -> [(gx, gy, z)]
    for cell, lst in samples.items():
        for z, k in lst:
            comp_samples[find(k)].append((cell[0], cell[1], z))
    print(f'map {a.map}: {len(tiles)} tiles, {len(polys)} polys, {len(comp_samples)} islands, '
          f'{sum(len(v) for v in comp_samples.values())} samples')

    # Seeds: every island with a sample near a seed point. NOT the largest island:
    # on 489 that is the out-of-bounds terrain around the valley.
    reached = set()
    if not seeds:
        sys.exit(f'map {a.map}: no seeds in {a.overrides}')
    for sx, sy, sz in seeds:
        best, bd = None, 1e9
        cell = (math.floor(sx / CELL), math.floor(sy / CELL))
        for dx in range(-2, 3):
            for dy in range(-2, 3):
                for z, k in samples.get((cell[0] + dx, cell[1] + dy), ()):
                    d = abs(z - sz) + abs(dx) + abs(dy)
                    if d < bd:
                        best, bd = find(k), d
        if best is None or bd > 6:
            print(f'  WARNING: seed ({sx},{sy},{sz}) is not on the navmesh')
        else:
            reached.add(best)
            print(f'  seed ({sx},{sy},{sz}) -> island of {len(comp_samples[best])} samples')

    # Reached-sample grid for neighbourhood queries.
    rgrid = defaultdict(list)

    def add_reached(root):
        for gx, gy, z in comp_samples[root]:
            rgrid[(gx, gy)].append(z)
    for r in reached:
        add_reached(r)

    R = math.ceil(MAX_REACH / CELL)
    B = R                                       # coarse block = max reach: neighbours suffice
    rblocks = set()

    def mark_blocks(root):
        for gx, gy, z in comp_samples[root]:
            rblocks.add((gx // B, gy // B))
    for r in reached:
        mark_blocks(r)

    def near_reached(gx, gy):
        bx, by = gx // B, gy // B
        return any((bx + i, by + j) in rblocks for i in (-1, 0, 1) for j in (-1, 0, 1))

    changed = True
    rounds = 0
    while changed:
        changed = False
        rounds += 1
        for root, lst in comp_samples.items():
            if root in reached:
                continue
            ok = False
            for gx, gy, z in lst:
                if not near_reached(gx, gy):
                    continue
                for dx in range(-R, R + 1):
                    for dy in range(-R, R + 1):
                        zs = rgrid.get((gx + dx, gy + dy))
                        if not zs:
                            continue
                        dist = math.hypot(dx, dy) * CELL
                        for zr in zs:
                            dz = z - zr                      # >0: target is higher
                            if dz > 0:
                                if dz <= JUMP_UP and dist <= JUMP_REACH:
                                    ok = True
                            elif dist <= drop_reach(-dz):
                                ok = True
                            if ok:
                                break
                        if ok:
                            break
                    if ok:
                        break
                if ok:
                    break
            if ok:
                reached.add(root)
                add_reached(root)
                mark_blocks(root)
                changed = True
    n_bad = len(comp_samples) - len(reached)
    print(f'  flood fill: {rounds} rounds, {len(reached)} islands legit, {n_bad} prohibited')

    # Final legit z per cell (+ overrides).
    def in_box(b, gx, gy, z):
        x, y = (gx + 0.5) * CELL, (gy + 0.5) * CELL
        return b[0] <= x <= b[3] and b[1] <= y <= b[4] and b[2] <= z <= b[5]

    legit_boxes = cfg.get('legit', [])
    forbid_boxes = forbid
    legit = defaultdict(list)
    bad = defaultdict(list)
    for root, lst in comp_samples.items():
        good = root in reached
        for gx, gy, z in lst:
            g = good
            if any(in_box(b, gx, gy, z) for b in legit_boxes):
                g = True
            if any(in_box(b, gx, gy, z) for b in forbid_boxes):
                g = False
            (legit if g else bad)[(gx, gy)].append(z)

    if not legit:
        sys.exit('nothing legit - check seeds')
    gxs = [c[0] for c in legit]
    gys = [c[1] for c in legit]
    minx, maxx, miny, maxy = min(gxs), max(gxs), min(gys), max(gys)
    w, h = maxx - minx + 1, maxy - miny + 1
    counts = bytearray(w * h)
    zs_out = []
    for gy in range(miny, maxy + 1):
        for gx in range(minx, maxx + 1):
            run = []
            for z in sorted(legit.get((gx, gy), ())):
                if not run or z - run[-1] > DEDUPE_Z:
                    run.append(z)
            run = run[:255]
            counts[(gy - miny) * w + (gx - minx)] = len(run)
            zs_out.extend(max(-32768, min(32767, round(z * 8))) for z in run)

    version = int(time.time())
    os.makedirs(a.out, exist_ok=True)
    out_path = os.path.join(a.out, f'{a.map:03d}.djs')
    with open(out_path, 'wb') as f:
        f.write(struct.pack('<4I 3f 3I', 0x31534A44, 1, a.map, version,
                            CELL, minx * CELL, miny * CELL, w, h, len(zs_out)))
        f.write(counts)
        if (40 + len(counts)) & 1:                  # sizeof(FileHeader) == 40
            f.write(b'\0')
        f.write(struct.pack(f'<{len(zs_out)}h', *zs_out))
    print(f'  wrote {out_path}: {w}x{h} cells, {len(zs_out)} heights, '
          f'{os.path.getsize(out_path)} bytes, dataVersion {version}')

    if a.png:
        allc = list(legit) + list(bad) + list(samples)
        bx0 = min(c[0] for c in allc); bx1 = max(c[0] for c in allc)
        by0 = min(c[1] for c in allc); by1 = max(c[1] for c in allc)
        pw, ph = bx1 - bx0 + 1, by1 - by0 + 1
        img = [bytearray(3 * pw) for _ in range(ph)]
        for (gx, gy) in bad:
            r = img[by1 - gy]; i = 3 * (gx - bx0); r[i:i + 3] = b'\xd0\x20\x20'
        for (gx, gy), lst in legit.items():
            r = img[by1 - gy]; i = 3 * (gx - bx0)
            r[i:i + 3] = b'\xd0\xa0\x20' if (gx, gy) in bad else b'\x30\xc0\x40'  # amber = stacked mix
        raw = b''.join(b'\0' + bytes(r) for r in img)

        def chunk(t, d):
            c = struct.pack('>I', len(d)) + t + d
            return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
        png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', pw, ph, 8, 2, 0, 0, 0)) +
               chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
        pp = os.path.join(a.out, f'{a.map:03d}_djs.png')
        open(pp, 'wb').write(png)
        print(f'  debug image {pp} ({pw}x{ph}; north up, x east-left flipped: x = column, y = row from top = max y)')

    if a.report:
        # What the double jump changes, from the data alone. Two jumps climb at most
        # 2 x APEX (second jump at the first one's apex).
        DJ = 2 * APEX + 0.25

        def lower_legit(gx, gy, z, rad):
            """Highest legit surface below z within rad cells, or None."""
            best = None
            for dx in range(-rad, rad + 1):
                for dy in range(-rad, rad + 1):
                    for lz in legit.get((gx + dx, gy + dy), ()):
                        if lz < z - 0.1 and (best is None or lz > best):
                            best = lz
            return best

        RR = 400.0                                  # report only near the seeds (the playable area)

        def near_seed(gx, gy):
            x, y = (gx + 0.5) * CELL, (gy + 0.5) * CELL
            return any((x - s[0]) ** 2 + (y - s[1]) ** 2 <= RR * RR for s in seeds)

        refuse, shortcut = [], []
        for root, lst in comp_samples.items():
            hits = []
            for gx, gy, z in lst:
                if not near_seed(gx, gy):
                    continue
                lz = lower_legit(gx, gy, z, 3)
                if lz is None:
                    continue
                if root not in reached:
                    if z - lz <= DJ:
                        hits.append((z - lz, gx, gy, z))
                elif JUMP_UP < z - lz <= DJ:
                    # legit, and 1.75-3.5 yd above legit ground within 3 yd: a double
                    # jump gets you up here straight from below (a shortcut spot)
                    hits.append((z - lz, gx, gy, z))
            if hits:
                hits.sort()
                d, gx, gy, z = hits[0]
                rec = {'island_samples': len(lst), 'reachable_samples': len(hits),
                       'at': [round((gx + 0.5) * CELL, 1), round((gy + 0.5) * CELL, 1), round(z, 1)],
                       'rise': round(d, 2)}
                (shortcut if root in reached else refuse).append(rec)
        refuse.sort(key=lambda r: -r['reachable_samples'])
        shortcut.sort(key=lambda r: -r['reachable_samples'])
        json.dump({'must_refuse': refuse, 'shortcuts': shortcut},
                  open(os.path.join(a.out, f'{a.map:03d}_report.json'), 'w'), indent=1)
        print(f'  report: {len(refuse)} prohibited islands within double-jump reach of legit ground, '
              f'{len(shortcut)} legit islands with spots only a double jump reaches from below')

    # Machine-readable summary of prohibited islands for the report.
    summ = []
    for root, lst in comp_samples.items():
        if root in reached:
            continue
        zs = [s[2] for s in lst]
        summ.append({'samples': len(lst),
                     'x': [min(s[0] for s in lst) * CELL, (max(s[0] for s in lst) + 1) * CELL],
                     'y': [min(s[1] for s in lst) * CELL, (max(s[1] for s in lst) + 1) * CELL],
                     'z': [round(min(zs), 1), round(max(zs), 1)]})
    summ.sort(key=lambda d: -d['samples'])
    json.dump(summ, open(os.path.join(a.out, f'{a.map:03d}_prohibited.json'), 'w'), indent=1)


if __name__ == '__main__':
    main()
