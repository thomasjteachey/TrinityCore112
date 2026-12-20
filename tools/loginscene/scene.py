"""Collect a map area as world-space draw batches.

A batch: dict(pos Nx3 f32, nrm Nx3, uv Nx2, idx Mx3 int, tex path or ndarray,
blend 0 opaque / 1 alpha-key / 2 alpha / 4 additive, two_sided, kind, name,
key = placement uid). Terrain batches carry tex=None plus chunk refs; they are
textured at export/preview time from bake.py.
"""
import math

import numpy as np

import wowdata as W

SKIP_M2 = ("\\CRITTER\\", "PARTICLEEMITTERS", "COLLISIONWALL",
           "\\LIGHTS\\FREESTANDINGTORCH", "SMOKEEMITTER", "ASHENVALEWISPS",
           "DRUIDWISP")


def quat_matrix(q):
    x, y, z, w = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0],
        [0, 0, 0, 1]], np.float64)


def xform(M, pos, nrm):
    p = pos.astype(np.float64) @ M[:3, :3].T + M[:3, 3]
    R = M[:3, :3]
    s = np.cbrt(abs(np.linalg.det(R))) or 1.0
    n = nrm.astype(np.float64) @ (R / s).T
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    return p.astype(np.float32), n.astype(np.float32)


def m2_batches(path, M, key):
    if any(s in path.upper() for s in SKIP_M2):
        return []
    m = W.read_m2(path)
    if m is None:
        return []
    pos, nrm = xform(M, m["pos"], m["nrm"])
    out = []
    for p in m["parts"]:
        ttype, tflags, tpath = p["tex"]
        if ttype != 0 or not tpath or p["layer"] > 0:
            continue
        if len(p["tri"]) == 0:
            continue
        used = np.unique(p["tri"])
        remap = np.full(len(pos), -1, np.int64)
        remap[used] = np.arange(len(used))
        blend = p["blend"]
        out.append({"pos": pos[used], "nrm": nrm[used], "uv": m["uv"][used],
                    "idx": remap[p["tri"]], "tex": tpath, "blend": blend,
                    "two_sided": bool(p["mflags"] & 0x4), "unlit": bool(p["mflags"] & 0x1),
                    "kind": "m2", "name": path, "key": key,
                    "wrap": (bool(tflags & 1), bool(tflags & 2))})
    return out


def wmo_batches(path, M, key, doodad_set, exterior_only=True):
    w = W.read_wmo(path, doodad_set)
    if w is None:
        return []
    out = []
    for gi, g in enumerate(w["groups"]):
        if exterior_only and not (g["flags"] & 0x8):
            continue
        pos, nrm = xform(M, g["verts"], g["normals"])
        for mat in np.unique(g["mat"]):
            if mat == 0xFF:
                continue
            sel = (g["mat"] == mat)
            # MOPY flag 0x04 = no render / detail-only collision? keep render tris
            tri = g["idx"][sel].astype(np.int64)
            used = np.unique(tri)
            remap = np.full(len(pos), -1, np.int64)
            remap[used] = np.arange(len(used))
            mt = w["mats"][mat]
            blend = mt["blend"]
            out.append({"pos": pos[used], "nrm": nrm[used], "uv": g["uvs"][used],
                        "idx": remap[tri], "tex": mt["tex"],
                        "blend": 0 if blend == 0 else 1 if blend == 1 else 2,
                        "two_sided": bool(mt["flags"] & 0x4), "unlit": bool(mt["flags"] & 0x1),
                        "kind": "wmo", "name": "%s#%d" % (path, gi), "key": key + ("g%d.%d" % (gi, mat),),
                        "mocv": g["colors"][used] if g["colors"] is not None else None,
                        "wrap": (True, True)})
    for di, (nm, p, q, s) in enumerate(w["doodads"]):
        D = M @ (np.block([[np.eye(3), np.array(p).reshape(3, 1)], [np.zeros((1, 3)), np.ones((1, 1))]])
                 @ quat_matrix(q) @ np.diag([s, s, s, 1.0]))
        out += m2_batches(nm, D, key + (di,))
    return out


def terrain_chunks(T):
    """[(tile, chunk, mtex)] for every MCNK."""
    out = []
    for tk, t in T.items():
        for c in t["MCNK"]:
            out.append((tk, c, t["MTEX"]))
    return out


def chunk_mesh(c, step=1, outer_override=None):
    """Chunk triangles at LOD `step` (1 = full 145-vertex mesh with inner
    verts, 2/4/8 = outer grid subsampled). Returns pos, uv(0..1 in chunk), idx."""
    xs, ys, outer, inner = W.chunk_grid(c)
    if outer_override is not None:
        outer = outer_override
    holes = c.holes
    if step == 1:
        P, UV = [], []
        for r in range(9):
            for k in range(9):
                P.append((xs[r], ys[k], outer[r, k])); UV.append((k / 8, r / 8))
        for r in range(8):
            for k in range(8):
                P.append((xs[r] - W.UNIT / 2, ys[k] - W.UNIT / 2, inner[r, k]))
                UV.append(((k + .5) / 8, (r + .5) / 8))
        I = []
        for r in range(8):
            for k in range(8):
                if holes and holes & (1 << ((r // 2) * 4 + (k // 2))):
                    continue
                a, b, cc, d = r * 9 + k, r * 9 + k + 1, (r + 1) * 9 + k + 1, (r + 1) * 9 + k
                m = 81 + r * 8 + k
                I += [(a, m, b), (b, m, cc), (cc, m, d), (d, m, a)]
        return np.array(P, np.float32), np.array(UV, np.float32), np.array(I, np.int64).reshape(-1, 3)
    n = 8 // step
    P, UV = [], []
    for r in range(0, 9, step):
        for k in range(0, 9, step):
            P.append((xs[r], ys[k], outer[r, k])); UV.append((k / 8, r / 8))
    I = []
    for r in range(n):
        for k in range(n):
            # skip the quad if every covered hole bit is set
            if holes:
                bits = [(1 << ((rr // 2) * 4 + (kk // 2)))
                        for rr in range(r * step, (r + 1) * step) for kk in range(k * step, (k + 1) * step)]
                if all(holes & b for b in bits):
                    continue
            a, b = r * (n + 1) + k, r * (n + 1) + k + 1
            d, cc = (r + 1) * (n + 1) + k, (r + 1) * (n + 1) + k + 1
            I += [(a, d, b), (b, d, cc)]
    return np.array(P, np.float32), np.array(UV, np.float32), np.array(I, np.int64).reshape(-1, 3)


# Server-spawned objects worth showing (not in the map data): model, world
# position, orientation. The Warsong Flag on its stand in the Horde flag room
# (BattlegroundWS.cpp BG_WS_OBJECT_H_FLAG, display 5913).
SPAWNS = [
    ("World\\Generic\\PVP\\CTFflags\\HordeCTFflag.mdx", (916.0226, 1434.405, 345.413), 0.01745329),
    ("World\\Generic\\PVP\\CTFflags\\AllianceCTFflag.mdx", (1540.423, 1481.325, 351.8284), 3.089233),
]


def spawn_matrix(pos, o, scale=1.0):
    c, s = np.cos(o), np.sin(o)
    return np.array([[c * scale, -s * scale, 0, pos[0]], [s * scale, c * scale, 0, pos[1]],
                     [0, 0, scale, pos[2]], [0, 0, 0, 1.0]])


def load_scene(mapname, tiles, doodads=True, wmos=True, interiors=False, spawns=False):
    T = W.load_terrain(mapname, tiles)
    batches = []
    if spawns:
        for si, (name, pos, o) in enumerate(SPAWNS):
            batches += m2_batches(name, spawn_matrix(pos, o), ("s", si))
    seen_m, seen_w = set(), set()
    for t in T.values():
        if wmos:
            for m in t.get("MODF", []):
                if m[1] in seen_w:
                    continue
                seen_w.add(m[1])
                name = t["MWMO"][t["MWID"][m[0]]]
                M = W.placement_matrix(m[2:5], m[5:8])
                batches += wmo_batches(name, M, ("w", m[1]), m[15], exterior_only=not interiors)
        if doodads:
            for m in t.get("MDDF", []):
                if m[1] in seen_m:
                    continue
                seen_m.add(m[1])
                name = t["MMDX"][t["MMID"][m[0]]]
                M = W.placement_matrix(m[2:5], m[5:8], m[8] / 1024.0)
                batches += m2_batches(name, M, ("d", m[1]))
    return T, batches
