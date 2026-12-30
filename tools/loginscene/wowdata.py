"""Read Warsong Gulch (or any 3.3.5a map) straight out of the client MPQs.

Terrain (MCNK heights, vertex colours, texture layers, alpha and shadow maps,
holes, old-style MCLQ water), placements (MDDF / MODF), WMO groups and static
M2 doodads, all converted to WORLD coordinates (X north, Y west, Z up).
"""
import functools
import io
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, r"C:\Projects\Gamedev\wow\tools\mpqpy")
sys.path.insert(0, r"C:\Projects\Gamedev\wow\clientedits\framexml\staged-centurion-ui\render")
from mpqread import MPQ  # noqa: E402
import blp  # noqa: E402

DATA = r"C:\Projects\Gamedev\wow\clients\centurion\Data"
# stock load order only: the login scene must not depend on any optional pack
ORDER = ["common.MPQ", "common-2.MPQ", "expansion.MPQ", "lichking.MPQ",
         "enUS\\locale-enUS.MPQ", "enUS\\expansion-locale-enUS.MPQ",
         "enUS\\lichking-locale-enUS.MPQ", "enUS\\patch-enUS.MPQ",
         "patch.MPQ", "patch-2.MPQ", "patch-3.MPQ",
         "enUS\\patch-enUS-2.MPQ", "enUS\\patch-enUS-3.MPQ"]

TILE = 1600.0 / 3.0            # 533.333
CHUNK = TILE / 16.0            # 33.333
UNIT = CHUNK / 8.0             # 4.1667
MID = 32.0 * TILE              # 17066.666


@functools.lru_cache(None)
def archives():
    out = []
    for n in ORDER:
        p = os.path.join(DATA, n)
        if os.path.exists(p):
            out.append(MPQ(p))
    return out


@functools.lru_cache(4096)
def fetch(rel):
    rel = rel.replace("/", "\\")
    hit = None
    for m in archives():
        if m.find(rel) is not None:
            hit = m
    return hit.extract(rel) if hit else None


def chunks(b, pos=0, end=None):
    end = len(b) if end is None else min(end, len(b))   # some backported groups claim more than they have
    out = []
    while pos + 8 <= end:
        mg = b[pos:pos + 4][::-1].decode("latin1")
        sz = struct.unpack_from("<I", b, pos + 4)[0]
        out.append((mg, pos + 8, sz))
        pos += 8 + sz
    return out


def strings(b, o, s):
    return [x.decode("latin1") for x in b[o:o + s].split(b"\0")[:-1]]


def string_table(b, o, s):
    """offset -> string, for MWMO/MMDX referenced by MWID/MMID offsets."""
    out, pos = {}, 0
    for x in b[o:o + s].split(b"\0")[:-1]:
        out[pos] = x.decode("latin1")
        pos += len(x) + 1
    return out


# ------------------------------------------------------------------ textures
@functools.lru_cache(512)
def texture(path, max_size=1024):
    """Decode a BLP to an RGBA float array (0..1), picking a mip <= max_size."""
    data = fetch(path)
    if data is None:
        return None
    b = blp.Blp(data)
    mip = 0
    w, h = b.width, b.height
    while max(w, h) > max_size and mip < 15:
        mip += 1
        w, h = max(1, w // 2), max(1, h // 2)
    try:
        im = b.image(mip)
    except Exception:
        im = b.image(0)
    return np.asarray(im.convert("RGBA"), dtype=np.float32) / 255.0


# ------------------------------------------------------------------- terrain
class Chunk:
    pass


def read_wdt_flags(mapname):
    w = fetch("World\\Maps\\%s\\%s.wdt" % (mapname, mapname))
    for mg, o, s in chunks(w):
        if mg == "MPHD":
            return struct.unpack_from("<I", w, o)[0]
    return 0


def read_adt(mapname, tx, ty, big_alpha):
    b = fetch("World\\Maps\\%s\\%s_%d_%d.adt" % (mapname, mapname, tx, ty))
    if b is None:
        return None
    t = {"MCNK": []}
    for mg, o, s in chunks(b):
        if mg == "MTEX":
            t["MTEX"] = strings(b, o, s)
        elif mg == "MMDX":
            t["MMDX"] = string_table(b, o, s)
        elif mg == "MMID":
            t["MMID"] = list(struct.unpack_from("<%dI" % (s // 4), b, o))
        elif mg == "MWMO":
            t["MWMO"] = string_table(b, o, s)
        elif mg == "MWID":
            t["MWID"] = list(struct.unpack_from("<%dI" % (s // 4), b, o))
        elif mg == "MDDF":
            t["MDDF"] = [struct.unpack_from("<2I3f3f2H", b, o + 36 * i) for i in range(s // 36)]
        elif mg == "MODF":
            t["MODF"] = [struct.unpack_from("<2I3f3f6f4H", b, o + 64 * i) for i in range(s // 64)]
        elif mg == "MCNK":
            t["MCNK"].append(parse_mcnk(b, o - 8, s, big_alpha))
    return t


def parse_mcnk(b, base, size, big_alpha):
    h = base + 8
    flags, ix, iy, nlay = struct.unpack_from("<4I", b, h)
    ofs = lambda k: struct.unpack_from("<I", b, h + k)[0]
    c = Chunk()
    c.flags, c.ix, c.iy = flags, ix, iy
    c.holes = struct.unpack_from("<H", b, h + 0x3C)[0]
    px, py, pz = struct.unpack_from("<3f", b, h + 0x68)
    c.pos = (px, py, pz)
    o = base + ofs(0x14) + 8
    c.heights = np.array(struct.unpack_from("<145f", b, o), dtype=np.float32) + pz
    mccv = ofs(0x74)
    if mccv and flags & 0x40:
        raw = np.frombuffer(b, np.uint8, 145 * 4, base + mccv + 8).reshape(145, 4).astype(np.float32)
        c.mccv = raw[:, [2, 1, 0]] / 127.0         # BGRA, 0x7F = 1.0
    else:
        c.mccv = None
    # layers
    o = base + ofs(0x1C) + 8
    c.layers = [struct.unpack_from("<4I", b, o + 16 * i) for i in range(nlay)]
    # alpha
    alpha_o = base + ofs(0x24) + 8
    c.alpha = []
    for li in range(1, nlay):
        tex, lflags, aofs, _eff = c.layers[li]
        p = alpha_o + aofs
        if big_alpha and lflags & 0x200:
            out = bytearray()
            while len(out) < 4096:
                hdr = b[p]; p += 1
                n = hdr & 0x7F
                if hdr & 0x80:
                    out += bytes([b[p]]) * n; p += 1
                else:
                    out += b[p:p + n]; p += n
            a = np.frombuffer(bytes(out[:4096]), np.uint8).reshape(64, 64).astype(np.float32) / 255.0
        elif big_alpha:
            a = np.frombuffer(b, np.uint8, 4096, p).reshape(64, 64).astype(np.float32) / 255.0
        else:
            raw = np.frombuffer(b, np.uint8, 2048, p)
            lo = raw & 0x0F
            hi = raw >> 4
            a = np.stack([lo, hi], axis=1).reshape(64, 64).astype(np.float32) / 15.0
            if not flags & 0x8000:   # "do not fix alpha map" unset: 63x63 + copied edge
                a[:, 63] = a[:, 62]
                a[63, :] = a[62, :]
        c.alpha.append(a)
    # shadow
    if flags & 0x1 and ofs(0x2C):
        raw = np.frombuffer(b, np.uint8, 512, base + ofs(0x2C) + 8)
        bits = np.unpackbits(raw, bitorder="little").reshape(64, 64)
        if not flags & 0x8000:
            bits[:, 63] = bits[:, 62]
            bits[63, :] = bits[62, :]
        c.shadow = bits.astype(np.float32)
    else:
        c.shadow = None
    # old-style liquid (MCLQ): flags 0x4 river, 0x8 ocean, 0x10 magma, 0x20 slime
    c.liquid = None
    lq_o, lq_s = ofs(0x60), ofs(0x64)
    if flags & 0x3C and lq_o and lq_s > 8:
        p = base + lq_o + 8
        lmin, lmax = struct.unpack_from("<2f", b, p)
        hts = []
        for k in range(81):
            hts.append(struct.unpack_from("<f", b, p + 8 + k * 8 + 4)[0])
        tiles = np.frombuffer(b, np.uint8, 64, p + 8 + 81 * 8).reshape(8, 8)
        kind = "ocean" if flags & 0x8 else "magma" if flags & 0x10 else "slime" if flags & 0x20 else "river"
        c.liquid = (kind, np.array(hts, np.float32).reshape(9, 9), tiles)
    return c


def chunk_grid(c):
    """World positions of the 9x9 outer grid (rows along -X, cols along -Y)."""
    px, py, _ = c.pos
    xs = px - np.arange(9) * UNIT
    ys = py - np.arange(9) * UNIT
    outer = np.array([c.heights[r * 17 + k] for r in range(9) for k in range(9)], np.float32).reshape(9, 9)
    inner = np.array([c.heights[r * 17 + 9 + k] for r in range(8) for k in range(8)], np.float32).reshape(8, 8)
    return xs, ys, outer, inner


def load_terrain(mapname, tiles):
    big = bool(read_wdt_flags(mapname) & 0x4)
    out = {}
    for tx, ty in tiles:
        t = read_adt(mapname, tx, ty, big)
        if t:
            out[(tx, ty)] = t
    return out


# ---------------------------------------------------------------- placements
def placement_matrix(pos, rot, scale=1.0):
    """4x4 local->WORLD for an MDDF/MODF entry (wowmapview convention).

    Local model (x,y,z) -> GL (x, z, -y); rotate about GL-up by (ry-90), then
    about GL-Z by -rx, then about GL-X by rz; translate by the ADT-space pos;
    ADT->world is (wx, wy, wz) = (MID - z, MID - x, y). rot (0,180,0) is the
    identity in world space."""
    rx, ry, rz = [math.radians(a) for a in rot]
    fix = np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]], np.float64)

    def rY(a):
        c, s = math.cos(a), math.sin(a)
        return np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1]])

    def rZ(a):
        c, s = math.cos(a), math.sin(a)
        return np.array([[c, -s, 0, 0], [s, c, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]])

    def rX(a):
        c, s = math.cos(a), math.sin(a)
        return np.array([[1, 0, 0, 0], [0, c, -s, 0], [0, s, c, 0], [0, 0, 0, 1]])

    T = np.eye(4); T[:3, 3] = pos
    S = np.diag([scale, scale, scale, 1.0])
    gl = T @ rY(math.radians(rot[1]) - math.pi / 2) @ rZ(-rx) @ rX(rz) @ S @ fix
    to_world = np.array([[0, 0, -1, MID], [-1, 0, 0, MID], [0, 1, 0, 0], [0, 0, 0, 1]], np.float64)
    return to_world @ gl


# --------------------------------------------------------------------- WMO
def read_wmo(root_rel, doodad_set=0):
    """Returns (materials, groups, doodads). groups: list of dicts with
    verts/normals/uvs/colors(MOCV or None)/tris[(i0,i1,i2,mat)]/flags.
    doodads: [(m2path, pos, quat(x,y,z,w), scale)] for the chosen set + set 0."""
    root = fetch(root_rel)
    if root is None:
        return None
    ch = {mg: (o, s) for mg, o, s in chunks(root)}
    o, s = ch["MOHD"]
    nTex, nGroups, nPortals, nLights, nModels, nDoodads, nSets = struct.unpack_from("<7I", root, o)
    amb = struct.unpack_from("<4B", root, o + 28)
    motx = root[ch["MOTX"][0]:ch["MOTX"][0] + ch["MOTX"][1]]

    def tex_at(ofs):
        if ofs >= len(motx):
            return ""
        return motx[ofs:motx.index(b"\x00", ofs)].decode("latin1")

    o, s = ch["MOMT"]
    mats = []
    for i in range(s // 64):
        flags, shader, blend, t1, ec, ef, t2, dc = struct.unpack_from("<8I", root, o + i * 64)
        mats.append({"flags": flags, "shader": shader, "blend": blend, "tex": tex_at(t1),
                     "tex2": tex_at(t2)})
    groups = []
    stem = root_rel[:-4]
    for g in range(nGroups):
        gb = fetch("%s_%03d.wmo" % (stem, g))
        if gb is None:
            continue
        gch = chunks(gb)
        mogp = [c for c in gch if c[0] == "MOGP"][0]
        gflags = struct.unpack_from("<I", gb, mogp[1] + 8)[0]
        sub = {}
        for mg, so, ss in chunks(gb, mogp[1] + 68, mogp[1] + mogp[2]):
            sub.setdefault(mg, (so, ss))
        vo, vs = sub["MOVT"]
        verts = np.frombuffer(gb, np.float32, vs // 4, vo).reshape(-1, 3).copy()
        no, ns = sub["MONR"]
        normals = np.frombuffer(gb, np.float32, ns // 4, no).reshape(-1, 3).copy()
        to, ts = sub["MOTV"]
        uvs = np.frombuffer(gb, np.float32, ts // 4, to).reshape(-1, 2).copy()
        colors = None
        if "MOCV" in sub and sub["MOCV"][1] >= 4 * len(verts):
            co, cs = sub["MOCV"]
            colors = np.frombuffer(gb, np.uint8, cs, co).reshape(-1, 4).astype(np.float32)[:, [2, 1, 0, 3]] / 255.0
        io_, is_ = sub["MOVI"]
        idx = np.frombuffer(gb, np.uint16, is_ // 2, io_).reshape(-1, 3)
        po, ps = sub["MOPY"]
        mopy = np.frombuffer(gb, np.uint8, ps, po).reshape(-1, 2)
        groups.append({"verts": verts, "normals": normals, "uvs": uvs, "colors": colors,
                       "idx": idx, "mat": mopy[:, 1].copy(), "pflags": mopy[:, 0].copy(),
                       "flags": gflags})
    # doodads
    doodads = []
    if "MODS" in ch and "MODD" in ch and "MODN" in ch:
        modn_o, modn_s = ch["MODN"]
        names = root[modn_o:modn_o + modn_s]
        o, s = ch["MODS"]
        sets = [struct.unpack_from("<20s3I", root, o + 32 * i) for i in range(s // 32)]
        mo, ms = ch["MODD"]
        defs = [struct.unpack_from("<I3f4ff4B", root, mo + 40 * i) for i in range(ms // 40)]
        wanted = set()
        for si in {0, doodad_set}:
            if si < len(sets):
                _n, start, count, _ = sets[si]
                wanted.update(range(start, start + count))
        for i in sorted(wanted):
            if i >= len(defs):
                continue
            d = defs[i]
            nofs = d[0] & 0xFFFFFF
            nm = names[nofs:names.index(b"\0", nofs)].decode("latin1")
            doodads.append((nm, d[1:4], d[4:8], d[8]))
    return {"mats": mats, "groups": groups, "doodads": doodads, "ambient": amb}


# ---------------------------------------------------------------------- M2
def read_m2(path):
    """Static geometry of an M2 (bind pose, skin 0, all geosets)."""
    p = path
    if p.lower().endswith((".mdx", ".mdl")):
        p = p[:-4] + ".m2"
    d = fetch(p)
    if d is None or d[:4] != b"MD20":
        return None
    arr = lambda o: struct.unpack_from("<2I", d, o)
    nv, ov = arr(0x3C)
    vraw = np.frombuffer(d, np.uint8, nv * 48, ov).reshape(nv, 48)
    pos = vraw[:, 0:12].copy().view(np.float32).reshape(nv, 3)
    bw = vraw[:, 12:16]
    bi = vraw[:, 16:20]
    nrm = vraw[:, 20:32].copy().view(np.float32).reshape(nv, 3)
    uv = vraw[:, 32:40].copy().view(np.float32).reshape(nv, 2)
    # bones: apply static pivot-free bind pose = identity; most doodads are
    # unanimated or sway only, so bind positions are the rest shape.
    nt, ot = arr(0x50)
    texs = []
    for i in range(nt):
        ttype, tflags, ln, no = struct.unpack_from("<4I", d, ot + 16 * i)
        texs.append((ttype, tflags, d[no:no + ln - 1].decode("latin1") if ln else ""))
    nm_, om = arr(0x70)
    mats = [struct.unpack_from("<HH", d, om + 4 * i) for i in range(nm_)]
    ntl, otl = arr(0x80)
    texlk = list(struct.unpack_from("<%dh" % ntl, d, otl)) if ntl else []
    ntr, otr = arr(0x90)
    nc, oc = arr(0x48)
    skin = fetch(p[:-3] + "00.skin")
    if skin is None:
        return None
    sarr = lambda o: struct.unpack_from("<2I", skin, o)
    nsv, osv = sarr(4)
    sv = np.frombuffer(skin, np.uint16, nsv, osv)
    nsi, osi = sarr(12)
    si = np.frombuffer(skin, np.uint16, nsi, osi)
    nsub, osub = sarr(28)
    subs = [struct.unpack_from("<10H", skin, osub + 48 * k) for k in range(nsub)]
    nbat, obat = sarr(36)
    bats = [struct.unpack_from("<bbHHHhHHHHHH", skin, obat + 24 * k) for k in range(nbat)]
    parts = []
    for bt in bats:
        flags, prio, shader, subi, subi2, coli, mati, layer, opc, texi, tu2, trani = bt[:12]
        if layer != 0 and False:
            pass
        sm = subs[subi]
        level = sm[1]
        istart = sm[4] + (level << 16)
        icount = sm[5]
        tri = sv[si[istart:istart + icount].astype(np.int64)].reshape(-1, 3)
        tex = texs[texlk[texi]] if texi < len(texlk) and texlk[texi] < len(texs) else (0, 0, "")
        mflags, mblend = mats[mati] if mati < len(mats) else (0, 0)
        parts.append({"tri": tri, "tex": tex, "mflags": mflags, "blend": mblend,
                      "geoset": sm[0], "layer": layer, "color": coli})
    return {"pos": pos, "nrm": nrm, "uv": uv, "parts": parts, "bw": bw, "bi": bi}
