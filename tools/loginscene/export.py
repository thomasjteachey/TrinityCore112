"""Build the Warsong Gulch login scene as a single glue M2.

    python export.py            -> staging dir (M2, skin, BLPs) + preview PNGs

The glue screen (AccountLogin, a ModelFFX) draws exactly one model through
the model's own camera 0, so the whole scene - terrain, both bases' exteriors,
trees and props, sky - is merged into one static M2:

* Visibility: an ID-buffer pass from the camera (both ends of its sway, at
  4:3, 16:9 and 21:9) counts the pixels each terrain chunk / WMO batch /
  doodad covers. Only what is seen goes in, biggest first, until the budget.
* Budget: an M2 has at most 65535 vertices (skin vertex list is u16), and a
  submesh's indexStart is u16. No stock model uses the skin section "level"
  field to go past that, so this doesn't either: every object submesh fits
  in the first 65535 indices and the terrain is the LAST submesh (start <=
  65535, count <= 65535).
* Lighting is baked: terrain into its atlas (splat + MCCV + MCSH + sun +
  haze), everything else through unlit materials whose batch colour is one of
  a few light levels picked per face (ambient + sun * N.L).
"""
import json
import math
import os
import struct
import sys
import time

import numpy as np
from PIL import Image

import bake
import preview
import scene
import wowdata as W

MAP = "PVPZone03"
TILES = [(x, y) for x in range(27, 31) for y in range(27, 31)]
# Low over the Horde base looking north (owner: the first angle was too high
# and the bases did not read). The glue draws the model in a 16:9 box even on
# ultrawide, so frame for 16:9 only. Sway stays off until a client test shows
# the hermite camera track is safe.
# Owner 12-20: a waving flag in its flag room, Horde or Alliance at 50/50 per
# game start. One model per side (WSG_SIDE=horde|alliance), each with a single
# camera 0: a second camera in one model was ignored by the login screen
# (SetCamera(1) still showed camera 0). AccountLogin.lua picks the model. Each
# flag keeps its own bone animation (seq 0, a 3300 ms wave) via a global sequence.
# "target" decides what of the room is kept, "aim" is where the published camera looks since 2026-12-21, a little lower.
CAMS = [
    {"eye": (926.0, 1430.5, 348.3), "target": (916.0, 1435.0, 346.8), "aim": (916.0943842, 1435.2097421, 346.05),
     "fov": 1.0, "sway": (0.0, 0.0, 0.0), "period_ms": 60000},
    {"eye": (1530.4, 1485.2, 354.7), "target": (1540.4, 1480.7, 353.2), "aim": (1540.3589634, 1480.6088078, 352.45),
     "fov": 1.0, "sway": (0.0, 0.0, 0.0), "period_ms": 60000},
]
CAM = CAMS[0]                     # model origin, sky centre, sequence length
# (model, BattlegroundWS.cpp spawn, turned 180 degrees): the Alliance flag
# spawns at o = 3.089, written as an exact half turn so the wave's rotation
# keys only need x/y negated.
FLAGS = [
    ("World\\Generic\\PVP\\CTFflags\\HordeCTFflag.m2", (916.0226, 1434.405, 345.413), False),
    ("World\\Generic\\PVP\\CTFflags\\AllianceCTFflag.m2", (1540.423, 1481.325, 351.8284), True),
]
FLAG_SEQ = 0
SIDE = os.environ.get("WSG_SIDE", "horde")
_si = {"horde": 0, "alliance": 1}[SIDE]
CAMS = [CAMS[_si]]
CAM = CAMS[0]
FLAGS = [FLAGS[_si]]
NEAR, FAR = 1.0, 3000.0
HAZE = np.array([0.74, 0.80, 0.86], np.float32)
HAZE_K = 0.00025
LEVELS = 8                       # light levels for object faces
OBJ_IDX_BUDGET = 65535            # indices before the terrain submesh
TER_IDX_BUDGET = 65535
VERT_BUDGET = 65535
ATLAS = 2048                      # 4096 is unproven in the client
LIT = False                       # leave objects to the screen's own lights (character screen)
CHUNK_RES = 512                   # widest bake of one terrain chunk

GLUE_DIR = "Interface\\Glues\\Models\\UI_MainMenu_Northrend"
# Horde keeps the stock name: without the login script it is what loads
MODEL_NAME = "UI_MainMenu_Northrend" if SIDE == "horde" else "UI_MainMenu_Northrend_Alliance"
ASSET_DIR = GLUE_DIR + "\\WSG"
STAGE = r"C:\Projects\Gamedev\wow\data\patch-staging\LoginWSG"
SCRATCH = os.environ.get("WSG_SCRATCH", os.path.join(STAGE, "_preview"))

# Test builds (2026-12-20: the first live build drew an all-black login).
#   safe    = everything inside what stock glue models do: <= 65535 indices in
#             the skin, a 2048 atlas, a static camera (interp 0, like the HD one)
#   minimal = the sky dome alone, static camera: proves the writer itself
VARIANT = os.environ.get("WSG_VARIANT", "full")
if VARIANT in ("safe", "minimal"):
    OBJ_IDX_BUDGET, TER_IDX_BUDGET, ATLAS = 36000, 29000, 2048
    for c in CAMS:
        c["sway"] = (0.0, 0.0, 0.0)
if VARIANT != "full":
    STAGE = STAGE + "_" + VARIANT


# ------------------------------------------------------------------ helpers
def norm(v):
    v = np.asarray(v, np.float64)
    return v / np.linalg.norm(v)


def cam_positions():
    out = []
    for c in CAMS:
        eye = np.array(c["eye"]); sw = np.array(c["sway"])
        out += [(eye - sw, c), (eye, c), (eye + sw, c)]
    return out


ASPECTS = [(1440, 1080), (1920, 1080), (2560, 1080)]


def terrain_draws(T, step=1, res=32):
    """One draw per chunk for the ID pass (texkey shared white)."""
    out = []
    for tk, t in T.items():
        for c in t["MCNK"]:
            p, uv, idx = scene.chunk_mesh(c, 1)
            if len(idx) == 0:
                continue
            out.append({"pos": p, "uv": uv, "idx": idx, "blend": 0, "texkey": "__white",
                        "texarr": np.ones((4, 4, 4), np.float32), "chunk": (tk, c)})
    return out


def visibility(T, batches):
    R = preview.Renderer()
    draws = []
    tdraws = terrain_draws(T)
    for i, d in enumerate(tdraws):
        d["oid"] = i
    objs = {}
    for b in batches:
        objs.setdefault(b["key"], []).append(b)
    okeys = list(objs)
    obj_draws = []
    for j, k in enumerate(okeys):
        for b in objs[k]:
            d = dict(b); d["texkey"] = b["tex"]; d["oid"] = len(tdraws) + j
            obj_draws.append(d)
    pix = {}
    for eye, cam in cam_positions():
        for size in ASPECTS:
            got = R.id_pass(tdraws + obj_draws, tuple(eye), cam["target"], size, cam["fov"], NEAR, FAR)
            for k, v in got.items():
                pix[k] = max(pix.get(k, 0), v)
    tvis = [(tdraws[i]["chunk"], pix[i]) for i in range(len(tdraws)) if pix.get(i, 0) > 0]
    ovis = [(okeys[j], objs[okeys[j]], pix[len(tdraws) + j]) for j in range(len(okeys))
            if pix.get(len(tdraws) + j, 0) > 0]
    return tvis, ovis


# ------------------------------------------------------------------ terrain
def pow2(n):
    return 1 << max(0, int(math.ceil(math.log2(max(1, n)))))


def chunk_step(p):
    if p > 9000:
        return 1
    if p > 1500:
        return 2
    if p > 150:
        return 4
    return 8


def build_terrain(tvis, scale=1.0):
    """Returns (verts[(pos,uv)], idx, atlas image). Steps from pixel counts,
    edges snapped to the coarser neighbour, bakes packed into one atlas."""
    info = {}
    for (tk, c), p in tvis:
        g = (tk[0] * 16 + c.ix, tk[1] * 16 + c.iy)
        info[g] = {"c": c, "tk": tk, "p": p, "step": chunk_step(p * scale)}
    # bake sizes; shrink until they fit the atlas
    for g, inf in info.items():
        inf["res"] = min(CHUNK_RES, max(16, pow2(math.sqrt(inf["p"]) * 1.6)))
    while True:
        area = sum(inf["res"] ** 2 for inf in info.values())
        if area <= ATLAS * ATLAS * 0.97:
            break
        biggest = max(inf["res"] for inf in info.values())
        for inf in info.values():
            if inf["res"] == biggest:
                inf["res"] //= 2
    # shelf-pack pow2 squares (sorted desc packs perfectly into pow2 rows)
    order = sorted(info, key=lambda g: -info[g]["res"])
    x = y = rowh = 0
    for g in order:
        r = info[g]["res"]
        if x + r > ATLAS:
            x, y, rowh = 0, y + rowh, 0
        info[g]["slot"] = (x, y)
        x += r
        rowh = max(rowh, r)
    assert y + rowh <= ATLAS, "atlas overflow"
    atlas = np.zeros((ATLAS, ATLAS, 3), np.float32)
    eye = np.array(CAM["eye"])
    P_all, UV_all, I_all = [], [], []
    base = 0
    for g in order:
        inf = info[g]; c = inf["c"]; r = inf["res"]; sx, sy = inf["slot"]
        mtex = T_GLOBAL[inf["tk"]]["MTEX"]
        img = bake.bake_chunk(c, mtex, r)
        # haze by distance to the eye, per texel
        xs, ys, outer, _ = W.chunk_grid(c)
        gx = np.linspace(xs[0], xs[-1], r)[:, None]
        gy = np.linspace(ys[0], ys[-1], r)[None, :]
        hz = bake.resize(outer, r)
        d = np.sqrt((gx - eye[0]) ** 2 + (gy - eye[1]) ** 2 + (hz - eye[2]) ** 2)
        f = (1 - np.exp(-d * HAZE_K))[..., None]
        img = img * (1 - f) + HAZE * f
        atlas[sy:sy + r, sx:sx + r] = img
        # mesh, edges snapped to coarser neighbours
        st = inf["step"]
        _, _, outer, _ = W.chunk_grid(c)
        outer = outer.copy()
        for edge, ng in (("top", (g[0], g[1] - 1)), ("bot", (g[0], g[1] + 1)),
                         ("left", (g[0] - 1, g[1])), ("right", (g[0] + 1, g[1]))):
            nst = info[ng]["step"] if ng in info else st
            e = max(st, nst)
            if e == 1:
                continue
            line = {"top": outer[0, :], "bot": outer[8, :], "left": outer[:, 0], "right": outer[:, 8]}[edge]
            snapped = line.copy()
            for k in range(9):
                if k % e:
                    a = (k // e) * e
                    b = a + e
                    t = (k - a) / e
                    snapped[k] = line[a] * (1 - t) + line[b] * t
            if edge == "top":
                outer[0, :] = snapped
            elif edge == "bot":
                outer[8, :] = snapped
            elif edge == "left":
                outer[:, 0] = snapped
            else:
                outer[:, 8] = snapped
        p, uv, idx = scene.chunk_mesh(c, st, outer)
        if len(idx) == 0:
            continue
        # uv -> atlas slot, half-texel inset
        u = (sx + 0.5 + uv[:, 0] * (r - 1)) / ATLAS
        v = (sy + 0.5 + uv[:, 1] * (r - 1)) / ATLAS
        P_all.append(p); UV_all.append(np.stack([u, v], 1)); I_all.append(idx + base)
        base += len(p)
    if not P_all:
        # indoor view: no ground in sight. Keep the terrain submesh (always the
        # last one) as one tiny triangle deep under the floor, and a tiny atlas.
        x, y, z = CAM["eye"]
        P = np.array([[x, y, z - 500], [x + 0.01, y, z - 500], [x, y + 0.01, z - 500]], np.float32)
        return P, np.zeros((3, 2), np.float32), np.array([[0, 1, 2]], np.int64), \
            np.zeros((64, 64, 3), np.float32), info
    P = np.vstack(P_all); UV = np.vstack(UV_all); I = np.vstack(I_all)
    return P, UV, I, atlas, info


# ------------------------------------------------------------------- objects
def light_level(n, two_sided):
    d = n @ bake.SUN
    if two_sided:
        d = 0.35 + 0.65 * np.abs(d)
    d = np.clip(d, 0, 1)
    return np.minimum((d * (LEVELS - 1) + 0.5).astype(np.int64), LEVELS - 1)


def level_color(k):
    d = k / (LEVELS - 1)
    return np.minimum(bake.AMB_COL + bake.SUN_COL * d, 1.0)


def select_objects(ovis):
    """Most screen pixels per triangle first, until the index budget."""
    # buildings first: a WMO with pieces missing reads as broken, a missing bush doesn't
    ovis = sorted(ovis, key=lambda o: -o[2] / (sum(len(b["idx"]) for b in o[1]) + 30)
                  * (10.0 if o[1][0]["kind"] == "wmo" else 1.0))
    chosen, idx_used, v_used = [], 0, 0
    for key, bl, p in ovis:
        ni = sum(len(b["idx"]) * 3 for b in bl)
        nv = sum(len(b["pos"]) for b in bl)
        if p < 12:
            continue
        if idx_used + ni > OBJ_IDX_BUDGET - 3000:     # keep room for the sky
            continue
        chosen.append((key, bl, p))
        idx_used += ni; v_used += nv
    return chosen, idx_used, v_used


# ------------------------------------------------------------------- flag
def _q_unpack(s):
    return (s + 32768) / 32767.0 if s < 0 else (s - 32767) / 32767.0


def _q_pack(f):
    return int(round(f * 32767 - 32768)) if f > 0 else int(round(f * 32767 + 32767))


def load_flag(origin, model, fpos, flip, bone_base):
    """The flag's own bones + one sequence of rotation and translation keys (looped
    through a global sequence, the model's own where the track names one) and its
    batches with bone weights, in model space.
    flip = half turn about Z: x,y of positions, pivots and quaternions negate."""
    d = W.fetch(model)
    A = lambda o: struct.unpack_from("<2I", d, o)
    ns, osq = A(0x1C)
    dur = struct.unpack_from("<I", d, osq + 64 * FLAG_SEQ + 4)[0]
    nb, ob = A(0x2C)
    off = np.array(fpos) - origin
    R = np.diag([-1.0, -1.0, 1.0]) if flip else np.eye(3)
    m = W.read_m2(model)
    used = int(m["bi"][m["bw"] > 0].max()) + 1
    bones = []
    for b in range(used):
        o = ob + 88 * b
        kb, fl, par, sm = struct.unpack_from("<iIhH", d, o)
        piv = R @ np.array(struct.unpack_from("<3f", d, o + 76)) + off
        interp, gs, nt, ot, nv, ov = struct.unpack_from("<hh4I", d, o + 36)
        rot = None
        if nt > FLAG_SEQ:
            ct, oT = struct.unpack_from("<2I", d, ot + 8 * FLAG_SEQ)
            cv, oV = struct.unpack_from("<2I", d, ov + 8 * FLAG_SEQ)
            if ct:
                qs = [struct.unpack_from("<4h", d, oV + 8 * k) for k in range(cv)]
                if flip:
                    qs = [(_q_pack(-_q_unpack(q[0])), _q_pack(-_q_unpack(q[1])), q[2], q[3]) for q in qs]
                rot = (interp, list(struct.unpack_from("<%dI" % ct, d, oT)), qs)
        # a CTF flag turns its bones, a battlefield banner's cloth moves them
        interp, gs, nt, ot, nv, ov = struct.unpack_from("<hh4I", d, o + 16)
        trans = None
        if nt > (FLAG_SEQ if gs < 0 else 0):
            at = 8 * (FLAG_SEQ if gs < 0 else 0)
            ct, oT = struct.unpack_from("<2I", d, ot + at)
            cv, oV = struct.unpack_from("<2I", d, ov + at)
            if ct:
                per = 3 if interp > 1 else 1            # hermite and bezier keys carry two tangents each
                vs = [tuple(R @ np.array(struct.unpack_from("<3f", d, oV + 12 * k))) for k in range(cv * per)]
                loop = struct.unpack_from("<I", d, A(0x14)[1] + 4 * gs)[0] if gs >= 0 else dur
                trans = (interp, list(struct.unpack_from("<%dI" % ct, d, oT)), vs, loop)
        bones.append({"flags": fl, "parent": par + bone_base if par >= 0 else -1,
                      "pivot": piv, "rot": rot, "trans": trans})
    parts = []
    for p in m["parts"]:
        ttype, tflags, tpath = p["tex"]
        if ttype != 0 or not tpath or p["layer"] > 0 or len(p["tri"]) == 0:
            continue
        vu = np.unique(p["tri"])
        remap = np.full(len(m["pos"]), -1, np.int64); remap[vu] = np.arange(len(vu))
        parts.append({"pos": m["pos"][vu] @ R.T + off + origin, "nrm": m["nrm"][vu] @ R.T, "uv": m["uv"][vu],
                      "idx": remap[p["tri"]], "tex": tpath, "blend": p["blend"],
                      "two_sided": bool(p["mflags"] & 0x4), "wrap": (bool(tflags & 1), bool(tflags & 2)),
                      "bw": m["bw"][vu].copy(), "bi": (m["bi"][vu].astype(np.int64) + 1 + bone_base)})
    return bones, dur, parts


def scaled(trans, by):
    """A bone's translation keys for a flag drawn that much bigger."""
    return trans and (trans[0], trans[1], [tuple(by * v for v in key) for key in trans[2]], trans[3])


# -------------------------------------------------------------------- sky
def sky_texture(w=1024, h=512, seed=7):
    """Vertical gradient + soft clouds, seamless in x (the dome wraps it)."""
    rng = np.random.default_rng(seed)
    yy = np.linspace(0, 1, h)[:, None]          # 0 = zenith, 0.62 = horizon
    top = np.array([0.26, 0.45, 0.84]); hor = np.array([0.62, 0.75, 0.91])
    t = np.clip(yy / 0.62, 0, 1) ** 1.6
    base = top * (1 - t[..., None]) + hor * t[..., None]
    base = np.broadcast_to(base, (h, w, 3)).copy()

    def noise(scale):
        gw, gh = max(2, w // scale), max(2, h // scale)
        g = rng.random((gh, gw)).astype(np.float32)
        im = Image.fromarray(g).resize((w, h), Image.BICUBIC)
        return np.asarray(im, np.float32)
    n = sum(noise(s) * a for s, a in ((128, 0.5), (64, 0.25), (32, 0.13), (16, 0.07), (8, 0.05)))
    # seamless: cross-fade the field with itself shifted half a width
    wx = np.abs(np.linspace(-1, 1, w))[None, :]
    n = n * (1 - wx) + np.roll(n, w // 2, axis=1) * wx
    n = (n - n.min()) / (n.max() - n.min())
    band = np.exp(-((yy - 0.40) / 0.18) ** 2)
    cl = np.clip((n - 0.52) * 2.5, 0, 1) * band * 0.8
    cloud = np.array([0.96, 0.96, 0.96])
    img = base * (1 - cl[..., None]) + cloud * cl[..., None]
    img[int(h * 0.62):] = hor
    return np.clip(img, 0, 1)


def sky_dome(center, radius=2400.0, nu=32, nv=12):
    P, UV, I = [], [], []
    for j in range(nv + 1):
        vv = j / nv                              # 0 zenith .. 1 = 20 deg below horizon
        el = math.radians(90 - vv * 110)
        for i in range(nu + 1):
            uu = i / nu
            az = uu * 2 * math.pi
            P.append((center[0] + radius * math.cos(el) * math.cos(az),
                      center[1] + radius * math.cos(el) * math.sin(az),
                      center[2] + radius * math.sin(el)))
            el_d = 90 - vv * 110
            v = (90 - el_d) / 90 * 0.62 if el_d >= 0 else 0.62 + (-el_d) / 20 * 0.3
            UV.append((uu * 2.0, v))
    for j in range(nv):
        for i in range(nu):
            a = j * (nu + 1) + i
            b, c, d = a + 1, a + nu + 2, a + nu + 1
            I += [(a, b, c), (a, c, d)]
    return np.array(P, np.float32), np.array(UV, np.float32), np.array(I, np.int64)


# ------------------------------------------------------------------- BLP out
def blp_dxt1(img):
    """BLP2 DXT1 (no alpha) with a complete mip chain."""
    im = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).convert("RGBA")
    levels, w, h = [im], im.width, im.height
    while w > 1 or h > 1:
        w, h = max(1, w // 2), max(1, h // 2)
        levels.append(levels[-1].resize((w, h), Image.LANCZOS))
    import io
    body, offs, sizes = b"", [0] * 16, [0] * 16
    for i, lv in enumerate(levels[:16]):
        src = lv
        if lv.width < 4 or lv.height < 4:
            src = lv.resize((max(4, lv.width), max(4, lv.height)))
        buf = io.BytesIO()
        src.save(buf, format="DDS", pixel_format="DXT1")
        chunk = buf.getvalue()[128:]
        if lv.width < 4 or lv.height < 4:
            chunk = chunk[:8]
        offs[i] = 148 + len(body)
        sizes[i] = len(chunk)
        body += chunk
    hdr = bytearray(148)
    hdr[0:4] = b"BLP2"
    struct.pack_into("<IBBBBII", hdr, 4, 1, 2, 0, 0, 1, im.width, im.height)
    struct.pack_into("<16I", hdr, 20, *offs)
    struct.pack_into("<16I", hdr, 84, *sizes)
    return bytes(hdr) + body


# ---------------------------------------------------------------------- M2
class Blocks:
    def __init__(self, base):
        self.base, self.parts, self.size = base, [], 0

    def add(self, data):
        if not data:
            return 0
        o = self.base + self.size
        pad = (-len(data)) % 16
        self.parts.append(data + b"\0" * pad)
        self.size += len(data) + pad
        return o

    def blob(self):
        return b"".join(self.parts)


def static_track(B, fmt, value):
    """M2Track with one key at t=0 for sequence 0 (v264 nested arrays)."""
    ts = B.add(struct.pack("<I", 0))
    vals = B.add(struct.pack("<" + fmt, *value))
    ts_arr = B.add(struct.pack("<2I", 1, ts))
    val_arr = B.add(struct.pack("<2I", 1, vals))
    return struct.pack("<hh4I", 0, -1, 1, ts_arr, 1, val_arr)


def keyed_track(B, interp, fmt, times, values):
    ts = B.add(struct.pack("<%dI" % len(times), *times))
    vals = B.add(b"".join(struct.pack("<" + fmt, *v) for v in values))
    ts_arr = B.add(struct.pack("<2I", len(times), ts))
    val_arr = B.add(struct.pack("<2I", len(times), vals))
    return struct.pack("<hh4I", interp, -1, 1, ts_arr, 1, val_arr)


def write_m2(groups, textures, renderflags, colors, origin, name, anim=None, attachments=()):
    """groups: list of dict(pos, nrm, uv, idx(local), tex, rf, color) in DRAW
    order; the last one may be big (terrain). attachments: model-space places for
    attachment ids 0, 1, ... on the root bone. Returns (m2 bytes, skin bytes)."""
    # vertex/index layout: submesh index ranges in group order; terrain last
    verts_pos, verts_nrm, verts_uv, verts_bw, verts_bi = [], [], [], [], []
    subs, all_idx = [], []
    vbase = ibase = 0
    for g in groups:
        nv = len(g["pos"])
        idx = g["idx"].reshape(-1) + vbase
        p = g["pos"] - origin
        mn, mx = p.min(0), p.max(0)
        c = (mn + mx) / 2
        rad = float(np.linalg.norm(p - c, axis=1).max())
        bw = g.get("bw")
        if bw is None:
            bw = np.zeros((nv, 4), np.uint8); bw[:, 0] = 255
            bi = np.zeros((nv, 4), np.int64)
        else:
            bi = g["bi"] * (bw > 0)
        subs.append({"vstart": vbase, "vcount": nv, "istart": ibase, "icount": len(idx),
                     "center": c, "radius": rad, "nbones": int(bi.max()) + 1,
                     "infl": int((bw > 0).sum(1).max())})
        verts_bw.append(bw); verts_bi.append(bi)
        assert ibase <= 0xFFFF and len(idx) <= 0xFFFF, (ibase, len(idx))
        verts_pos.append(p); verts_nrm.append(g["nrm"]); verts_uv.append(g["uv"])
        all_idx.append(idx)
        vbase += nv; ibase += len(idx)
    assert vbase <= 0xFFFF, vbase
    pos = np.vstack(verts_pos).astype(np.float32)
    nrm = np.vstack(verts_nrm).astype(np.float32)
    uv = np.vstack(verts_uv).astype(np.float32)
    idx = np.concatenate(all_idx).astype(np.uint16)
    vbw = np.vstack(verts_bw).astype(np.uint8)
    vbi = np.vstack(verts_bi).astype(np.uint8)
    vmn, vmx = pos.min(0), pos.max(0)
    vc = (vmn + vmx) / 2
    vrad = float(np.linalg.norm(pos - vc, axis=1).max())

    HDR = 304
    B = Blocks(HDR)
    name_b = name.encode() + b"\0"
    ofs_name = B.add(name_b)
    dur = CAM["period_ms"]
    seq = struct.pack("<HHIfIhHIII", 0, 0, dur, 0.0, 0x20, 32767, 0, 0, 0, 0)
    seq += struct.pack("<6f", *vmn, *vmx) + struct.pack("<f", vrad) + struct.pack("<hH", -1, 0)
    ofs_seq = B.add(seq)
    empty = struct.pack("<hh4I", 0, -1, 0, 0, 0, 0)
    bone = struct.pack("<iIhH", -1, 0, -1, 0) + struct.pack("<I", 0) + empty * 3 + struct.pack("<3f", 0, 0, 0)
    globals_ = []
    nbones = 1
    if anim:
        fbones = []
        for bl, gdur in anim:
            globals_.append(gdur)
            fbones += [dict(b, gseq=len(globals_) - 1) for b in bl]
        for fb in fbones:
            par = fb["parent"] + 1 if fb["parent"] >= 0 else -1
            if fb["rot"]:
                interp, times, quats = fb["rot"]
                rt = keyed_track(B, interp, "4h", times, quats)
                rt = rt[:2] + struct.pack("<h", fb["gseq"]) + rt[4:]
            else:
                rt = empty
            tt = empty
            if fb.get("trans"):
                interp, times, moves, loop = fb["trans"]
                if loop not in globals_:
                    globals_.append(loop)
                tt = keyed_track(B, interp, "3f", times, moves)
                tt = tt[:2] + struct.pack("<h", globals_.index(loop)) + tt[4:]
            bone += (struct.pack("<iIhH", -1, fb["flags"], par, 0) + struct.pack("<I", 0)
                     + tt + rt + empty + struct.pack("<3f", *fb["pivot"]))
        nbones += len(fbones)
    ofs_bone = B.add(bone)
    ofs_glob = B.add(struct.pack("<%dI" % len(globals_), *globals_)) if globals_ else 0
    ofs_keylk = B.add(struct.pack("<h", -1))
    vraw = np.zeros(len(pos), dtype=[("p", "<f4", 3), ("w", "u1", 4), ("i", "u1", 4),
                                     ("n", "<f4", 3), ("t", "<f4", 2), ("t2", "<f4", 2)])
    vraw["p"] = pos; vraw["w"] = vbw; vraw["i"] = vbi; vraw["n"] = nrm; vraw["t"] = uv
    ofs_verts = B.add(vraw.tobytes())
    # colours: colour track (C3Vector) + alpha track (fixed16)
    col_blob = b""
    for c in colors:
        col_blob += static_track(B, "3f", tuple(float(x) for x in c)) + static_track(B, "h", (32767,))
    ofs_col = B.add(col_blob)
    # textures
    tex_names = [B.add(p.encode() + b"\0") for p, _f in textures]
    ofs_tex = B.add(b"".join(struct.pack("<4I", 0, f, len(p) + 1, o)
                             for (p, f), o in zip(textures, tex_names)))
    ofs_transp = B.add(static_track(B, "h", (32767,)))
    ofs_texrep = B.add(struct.pack("<h", -1))
    ofs_rf = B.add(b"".join(struct.pack("<HH", f, b) for f, b in renderflags))
    # The client sends a submesh's bones only when its list starts elsewhere than that of the one drawn before. So what
    # does not move has the root alone, at 0, and everything on moving bones the whole list, a second time behind it.
    lookup = [0] + list(range(nbones)) if nbones > 1 else [0]
    ofs_bonelk = B.add(struct.pack("<%dh" % len(lookup), *lookup))
    ofs_texlk = B.add(struct.pack("<%dh" % len(textures), *range(len(textures))))
    ofs_tulk = B.add(struct.pack("<h", 0))
    ofs_trlk = B.add(struct.pack("<h", 0))
    ofs_uvlk = B.add(struct.pack("<h", -1))
    # cameras: hermite sway around the base position, static target
    cams = b""
    for C in CAMS:
        eye = np.array(C["eye"]) - origin
        tgt = np.array(C.get("aim", C["target"])) - origin
        sw = np.array(C["sway"])
        # three keys, zero tangents: an eased back-and-forth
        times = [0, dur // 2, dur]
        offs = [-sw, sw, -sw]
        pos_keys = [tuple(o) + (0.0,) * 6 for o in offs]
        cam = struct.pack("<I3f", 0xFFFFFFFF, C["fov"], FAR, 0.2)
        if any(C["sway"]):
            cam += keyed_track(B, 2, "9f", times, pos_keys)
        else:
            cam += keyed_track(B, 0, "9f", [0], [(0.0,) * 9])
        cam += struct.pack("<3f", *eye)
        interp = 1 if any(C["sway"]) else 0
        cam += keyed_track(B, interp, "9f", [0], [(0.0,) * 9])
        cam += struct.pack("<3f", *tgt)
        cam += keyed_track(B, interp, "3f", [0], [(0.0, 0.0, 0.0)])
        assert len(cam) == 100
        cams += cam
    ofs_cam = B.add(cams)
    ofs_camlk = B.add(struct.pack("<h", -1))
    ofs_att = B.add(b"".join(struct.pack("<IHH3f", i, 0, 0, *p) + static_track(B, "B", (1,))
                             for i, p in enumerate(attachments)))
    ofs_attlk = B.add(struct.pack("<%dH" % len(attachments), *range(len(attachments))))

    hdr = struct.pack("<4sI", b"MD20", 264)
    hdr += struct.pack("<2I", len(name_b), ofs_name)
    hdr += struct.pack("<I", 0)
    hdr += struct.pack("<2I", len(globals_), ofs_glob)       # global sequences
    hdr += struct.pack("<2I", 1, ofs_seq)
    hdr += struct.pack("<2I", 0, 0)                          # sequence lookup
    hdr += struct.pack("<2I", nbones, ofs_bone)
    hdr += struct.pack("<2I", 1, ofs_keylk)
    hdr += struct.pack("<2I", len(pos), ofs_verts)
    hdr += struct.pack("<I", 1)                              # skin profiles
    hdr += struct.pack("<2I", len(colors), ofs_col)
    hdr += struct.pack("<2I", len(textures), ofs_tex)
    hdr += struct.pack("<2I", 1, ofs_transp)
    hdr += struct.pack("<2I", 0, 0)                          # texture transforms
    hdr += struct.pack("<2I", 1, ofs_texrep)
    hdr += struct.pack("<2I", len(renderflags), ofs_rf)
    hdr += struct.pack("<2I", len(lookup), ofs_bonelk)
    hdr += struct.pack("<2I", len(textures), ofs_texlk)
    hdr += struct.pack("<2I", 1, ofs_tulk)
    hdr += struct.pack("<2I", 1, ofs_trlk)
    hdr += struct.pack("<2I", 1, ofs_uvlk)
    hdr += struct.pack("<6f", *vmn, *vmx) + struct.pack("<f", vrad)
    hdr += struct.pack("<6f", *vmn, *vmx) + struct.pack("<f", vrad)
    hdr += struct.pack("<2I", 0, 0) * 3                      # collision
    hdr += struct.pack("<2I", len(attachments), ofs_att)
    hdr += struct.pack("<2I", len(attachments), ofs_attlk)
    hdr += struct.pack("<2I", 0, 0)                          # events
    hdr += struct.pack("<2I", 0, 0)                          # lights
    hdr += struct.pack("<2I", len(CAMS), ofs_cam)
    hdr += struct.pack("<2I", 1, ofs_camlk)
    hdr += struct.pack("<2I", 0, 0) * 2                      # ribbons, particles
    assert len(hdr) == HDR, len(hdr)
    m2 = hdr + B.blob()

    SH = 48
    S = Blocks(SH)
    ofs_sv = S.add(np.arange(len(pos), dtype=np.uint16).tobytes())
    ofs_si = S.add(idx.tobytes())
    ofs_sb = S.add(vbi.tobytes())
    sub_blob = b""
    for s in subs:
        sub_blob += struct.pack("<10H", 0, 0, s["vstart"], s["vcount"], s["istart"], s["icount"],
                                *((nbones, 1) if s["nbones"] > 1 else (1, 0)), s["infl"], 0)
        sub_blob += struct.pack("<3f", *s["center"]) + struct.pack("<3f", *s["center"]) + struct.pack("<f", s["radius"])
    ofs_sub = S.add(sub_blob)
    bat = b""
    for i, g in enumerate(groups):
        bat += struct.pack("<bbHHHhHHHHHHH", 0x10, 0, 0, i, i, g["color"], g["rf"], 0, 1, g["tex"], 0, 0, 0)
    ofs_bat = S.add(bat)
    skin = struct.pack("<4s10I", b"SKIN", len(pos), ofs_sv, len(idx), ofs_si, len(pos), ofs_sb,
                       len(subs), ofs_sub, len(groups), ofs_bat) + struct.pack("<I", 21)
    skin += S.blob()
    return m2, skin


# --------------------------------------------------------------------- main
T_GLOBAL = {}


def main():
    t0 = time.time()
    os.makedirs(SCRATCH, exist_ok=True)
    T, batches = scene.load_scene(MAP, TILES, interiors=True)
    T_GLOBAL.update(T)
    print("scene: %d batches (%.1fs)" % (len(batches), time.time() - t0))
    tvis, ovis = visibility(T, batches)
    print("visible: %d chunks, %d objects (%.1fs)" % (len(tvis), len(ovis), time.time() - t0))

    chosen, oi, ov = select_objects(ovis)
    print("objects: %d of %d, %d tris, %d verts" % (len(chosen), len(ovis), oi // 3, ov))

    scale = 1.0
    while True:
        P, UV, I, atlas, info = build_terrain(tvis, scale)
        if len(I) * 3 <= TER_IDX_BUDGET and len(P) + ov + 1000 <= VERT_BUDGET:
            break
        scale *= 0.7
        print("  terrain over budget (%d tris, %d verts), LOD scale %.2f" % (len(I), len(P), scale))
    steps = {}
    for inf in info.values():
        steps[inf["step"]] = steps.get(inf["step"], 0) + 1
    print("terrain: %d tris, %d verts, steps %s (%.1fs)" % (len(I), len(P), steps, time.time() - t0))

    # --- assemble groups
    textures, tex_ix = [], {}
    rflags, rf_ix = [], {}
    # last colour: additive glows (the flag room's OrcCTFFlagPlaceGlow) at the
    # faint strength they have in game instead of full white
    colors = [np.ones(3)] + [level_color(k) for k in range(LEVELS)] + [np.full(3, 0.4)]

    def tex_id(path, flags):
        k = (path.lower(), flags)
        if k not in tex_ix:
            tex_ix[k] = len(textures); textures.append((path, flags))
        return tex_ix[k]

    def rf_id(flags, blend):
        k = (flags, blend)
        if k not in rf_ix:
            rf_ix[k] = len(rflags); rflags.append(k)
        return rf_ix[k]

    merged = {}
    for key, bl, p in chosen:
        for b in bl:
            tflags = (1 if b["wrap"][0] else 0) | (2 if b["wrap"][1] else 0)
            ti = tex_id(b["tex"], tflags)
            lit = LIT and not b["unlit"] and b["blend"] < 2
            fl = (0 if lit else 0x1) | 0x2 | (0x4 if b["two_sided"] else 0) | (0x10 if b["blend"] >= 2 else 0)
            ri = rf_id(fl, b["blend"])
            tri = b["idx"]
            if b["unlit"] or lit:
                lv = np.full(len(tri), -1)
            else:
                fn = b["nrm"][tri].mean(1)
                fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-9)
                lv = light_level(fn, b["two_sided"] or b["blend"] == 1)
            for L in np.unique(lv):
                ci = 0 if L < 0 else 1 + int(L)
                if b["blend"] == 4:
                    ci = 1 + LEVELS
                sel = tri[lv == L]
                used = np.unique(sel)
                remap = np.full(len(b["pos"]), -1, np.int64); remap[used] = np.arange(len(used))
                g = merged.setdefault((ri, ti, ci), {"pos": [], "nrm": [], "uv": [], "idx": [], "n": 0,
                                                     "blend": b["blend"]})
                g["idx"].append(remap[sel] + g["n"])
                g["pos"].append(b["pos"][used]); g["nrm"].append(b["nrm"][used]); g["uv"].append(b["uv"][used])
                g["n"] += len(used)
    groups = []
    # sky first (drawn first, no depth write)
    sp, su, si = sky_dome(np.array(CAM["eye"]))
    sky_name = ASSET_DIR + "\\WSG_Sky.blp"
    groups.append({"pos": sp, "nrm": np.tile([0, 0, -1.0], (len(sp), 1)), "uv": su, "idx": si,
                   "tex": tex_id(sky_name, 1), "rf": rf_id(0x1 | 0x2 | 0x4 | 0x10, 0), "color": -1, "blend": -1})
    # terrain batch drawn second; its submesh is still last in the index buffer
    ter_name = ASSET_DIR + "\\WSG_Terrain.blp"
    ter = {"pos": P, "nrm": np.tile([0, 0, 1.0], (len(P), 1)), "uv": UV, "idx": I,
           "tex": tex_id(ter_name, 0), "rf": rf_id(0x1 | 0x2 | 0x4, 0), "color": -1, "blend": 0}
    if VARIANT == "minimal":
        textures[:] = [textures[groups[0]["tex"]]]
        groups[0]["tex"] = 0
        rflags[:] = [rflags[groups[0]["rf"]]]
        groups[0]["rf"] = 0
        m2, skin = write_m2(groups, textures, rflags, colors, np.array(CAM["eye"]), MODEL_NAME)
        out_dir = os.path.join(STAGE, *GLUE_DIR.split("\\"))
        os.makedirs(os.path.join(out_dir, "WSG"), exist_ok=True)
        open(os.path.join(out_dir, MODEL_NAME + ".m2"), "wb").write(m2)
        open(os.path.join(out_dir, MODEL_NAME + "00.skin"), "wb").write(skin)
        open(os.path.join(out_dir, "WSG", "WSG_Sky.blp"), "wb").write(blp_dxt1(sky_texture()))
        print("minimal: %d verts" % len(groups[0]["pos"]))
        return
    objs = []
    for (ri, ti, ci), g in merged.items():
        objs.append({"pos": np.vstack(g["pos"]), "nrm": np.vstack(g["nrm"]), "uv": np.vstack(g["uv"]),
                     "idx": np.vstack(g["idx"]), "tex": ti, "rf": ri, "color": ci if ci else -1,
                     "blend": g["blend"]})
    anim, fparts, nb = [], [], 0
    for model, fpos, flip in FLAGS:
        fb, fdur, fp = load_flag(np.array(CAM["eye"]), model, fpos, flip, nb)
        anim.append((fb, fdur)); fparts += fp; nb += len(fb)
    for p in fparts:
        tflags = (1 if p["wrap"][0] else 0) | (2 if p["wrap"][1] else 0)
        fl = 0x1 | 0x2 | (0x4 if p["two_sided"] else 0) | (0x10 if p["blend"] >= 2 else 0)
        objs.append({"pos": p["pos"], "nrm": p["nrm"], "uv": p["uv"], "idx": p["idx"],
                     "tex": tex_id(p["tex"], tflags), "rf": rf_id(fl, p["blend"]),
                     "color": 1 + LEVELS - 2, "blend": p["blend"], "bw": p["bw"], "bi": p["bi"]})
    objs.sort(key=lambda g: (g["blend"] >= 2, g["blend"]))
    # index-buffer order: sky, objects, terrain (last); batch order: sky,
    # terrain, opaque/alpha-key objects, blended objects
    ordered = [groups[0]] + objs + [ter]
    origin = np.array(CAM["eye"])
    m2, skin = write_m2(ordered, textures, rflags, colors, origin, MODEL_NAME, anim=anim)
    # reorder batches: rewrite the skin's batch table so terrain draws second
    skin = reorder_batches(skin, len(ordered))

    out_dir = os.path.join(STAGE, *GLUE_DIR.split("\\"))
    os.makedirs(os.path.join(out_dir, "WSG"), exist_ok=True)
    open(os.path.join(out_dir, MODEL_NAME + ".m2"), "wb").write(m2)
    open(os.path.join(out_dir, MODEL_NAME + "00.skin"), "wb").write(skin)
    open(os.path.join(out_dir, "WSG", "WSG_Terrain.blp"), "wb").write(blp_dxt1(atlas))
    sky = sky_texture()
    open(os.path.join(out_dir, "WSG", "WSG_Sky.blp"), "wb").write(blp_dxt1(sky))
    Image.fromarray((atlas * 255).astype(np.uint8)).resize((1024, 1024)).save(os.path.join(SCRATCH, "atlas.png"))
    print("M2 %d KB, skin %d KB, %d verts, %d tris, %d submeshes, %d textures (%.1fs)" % (
        len(m2) // 1024, len(skin) // 1024, sum(len(g["pos"]) for g in ordered),
        sum(len(g["idx"]) for g in ordered), len(ordered), len(textures), time.time() - t0))


def reorder_batches(skin, n):
    """Draw order: sky (0), terrain (n-1), then the rest in index order."""
    nb, ob = struct.unpack_from("<2I", skin, 36)
    rows = [skin[ob + 24 * i: ob + 24 * (i + 1)] for i in range(nb)]
    order = [0, n - 1] + list(range(1, n - 1))
    new = b"".join(rows[i] for i in order)
    return skin[:ob] + new + skin[ob + 24 * nb:]


if __name__ == "__main__":
    main()
