"""Build the character screen's other places for the group: battlegrounds besides Warsong Gulch.

    python groupplaces.py arathi|gilneas|twinpeaks alliance|horde [preview folder]

Like flagroom.py, one static M2 per place and side (Interface\\Glues\\Models\\UI_Group<Place><Side>), with the side's
flag waving. Everything is collected and baked in the map's own coordinates and turned into the group's when the
model is written: the selected character stands at the origin, +x points at the camera, +y to the right of the screen.
The ground is levelled where the group stands, so that nobody sinks in or floats. The client draws the characters and
moves its own camera (centurion-mados, WoW/Source/Glue/CharacterRoster.cpp).

Two sides of an outdoor place differ only in the flag, so the second one uses the first one's pictures.
"""
import math
import os
import shutil
import sys

import numpy as np

place = sys.argv[1] if len(sys.argv) > 1 else "arathi"
side = sys.argv[2] if len(sys.argv) > 2 else "alliance"
os.environ["WSG_VARIANT"] = "safe"
import wowdata as W  # noqa: E402
W.ORDER += ["patch-4.MPQ", "patch-X.MPQ"]    # Battle for Gilneas and Twin Peaks; every installed client has them
import bake  # noqa: E402
import export as E  # noqa: E402
import scene  # noqa: E402

CTF = "World\\Generic\\PVP\\CTFflags\\%sCTFflag.m2" % side.capitalize()
BANNER = "World\\Generic\\PVP\\BattlefieldBanners\\BattlefieldBanner%sFlagOnly.m2" % side.capitalize()

# flag: where the server puts it and how it is turned; from: the way from the flag to the camera, in degrees; front:
# yards from the flag to the selected character; beside: how far to the right of them it is seen; light: of the ground;
# room: indices for the objects and for the ground (together no more than a skin holds); face: turns the banner and its
# post so that far from the camera instead, where the map shows them edge on
PLACES = {
    ("arathi", side): dict(map="PVPZone04", flag=(977.0156, 1046.616, -44.80923), turn=-2.600541, model=BANNER, scale=1.0,
                           way=101.0, front=9.0, beside=2.6, light=1.0, sky=None, room=(46000, 18500)),
    ("gilneas", side): dict(map="Gilneas_BG_2", flag=(980.0446, 948.7411, 12.650), turn=5.904071, model=BANNER, scale=1.0,
                            way=266.0, front=9.0, beside=2.6, light=1.9, sky=(0.60, 0.66, 0.74),
                            room=(56000, 8500), face=-20.0),
    ("twinpeaks", "alliance"): dict(map="CataclysmCTF", flag=(2118.210, 191.621, 44.052), turn=5.741259, model=CTF,
                                    scale=2.0, way=328.0, front=10.0, beside=2.2, light=1.0, sky=None, room=(62000, 3000)),
    ("twinpeaks", "horde"): dict(map="CataclysmCTF", flag=(1578.380, 344.037, 2.419), turn=3.055978, model=CTF,
                                 scale=2.0, way=178.0, front=10.0, beside=2.2, light=1.0, sky=None, room=(62000, 3000)),
}
P = PLACES[place, side]
NAMES = {"arathi": "Arathi", "gilneas": "Gilneas", "twinpeaks": "TwinPeaks"}
OUTDOORS = place != "twinpeaks"
CAMERA = 10.5                    # farthest the client's camera goes from the selected character
STAND = (-7.0, 3.0, 8.5)         # levelled outdoors: x from, x to, half width in y (the rooms are flat)
EDGE = 4.0                       # and how far it takes to meet the real ground

way = math.radians(P["way"])
flag = np.array(P["flag"])
TURNED = 0.0
if "face" in P:
    TURNED = way + math.radians(P["face"]) - P["turn"]
    P["turn"] += TURNED
# rows are the group's axes in the map
axes = np.array([[math.cos(way), math.sin(way), 0.0], [-math.sin(way), math.cos(way), 0.0], [0.0, 0.0, 1.0]])
origin = flag + P["front"] * axes[0] - P["beside"] * axes[1]


def to_group(pos):
    return (np.asarray(pos, np.float64) - origin) @ axes.T


def to_map(pos):
    return tuple(float(v) for v in np.asarray(pos, np.float64) @ axes + origin)


# ------------------------------------------------------------------ the map's part
def tiles_round(point, reach):
    corners = [((W.MID - point[1] + dx) / W.TILE, (W.MID - point[0] + dy) / W.TILE)
               for dx in (-reach, reach) for dy in (-reach, reach)]
    xs, ys = [int(c[0]) for c in corners], [int(c[1]) for c in corners]
    return [(x, y) for x in range(min(xs), max(xs) + 1) for y in range(min(ys), max(ys) + 1)]


def surface(batches, T, x, y, top):
    """The highest ground at a point of the map that is not above `top`."""
    best = None
    meshes = [(b["pos"], b["idx"]) for b in batches if b["kind"] == "wmo"]
    if OUTDOORS:
        meshes = [scene.chunk_mesh(c, 1)[::2] for t in T.values() for c in t["MCNK"]]
    for pos, idx in meshes:
        if len(idx) == 0 or not (pos[:, 0].min() <= x <= pos[:, 0].max() and pos[:, 1].min() <= y <= pos[:, 1].max()):
            continue
        a, b, c = (pos[idx[:, k]].astype(np.float64) for k in range(3))
        d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
        ok = np.abs(d) > 1e-6
        a, b, c, d = a[ok], b[ok], c[ok], d[ok]
        u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / d
        v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / d
        z = u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2]
        z = z[(u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001) & (z <= top)]
        if len(z):
            best = max(z.max(), best if best is not None else -1e9)
    return best


def about(b, angle):
    c, s = math.cos(angle), math.sin(angle)
    m = np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
    b["pos"] = ((b["pos"] - flag) @ m + flag).astype(np.float32)
    b["nrm"] = (b["nrm"] @ m).astype(np.float32)


def in_the_way(b):
    """Something that would stand among the characters, or between them and the camera."""
    if b["kind"] != "m2" or (P["flag"][0] - b["pos"][:, 0].mean()) ** 2 + (P["flag"][1] - b["pos"][:, 1].mean()) ** 2 < 4:
        return False
    p = to_group(b["pos"])
    lo, hi = p.min(0), p.max(0)
    if hi[2] < 0.05 or lo[2] > 3.5:
        return False
    among = hi[0] > STAND[0] and lo[0] < STAND[1] and hi[1] > -6.5 and lo[1] < 6.5
    before = hi[0] > STAND[1] and lo[0] < CAMERA + 1.5 and hi[1] > -5.0 and lo[1] < 5.0
    return among or before


load_scene = scene.load_scene


def load_place(*_args, **_kw):
    T, batches = load_scene(P["map"], tiles_round(flag, 330.0 if OUTDOORS else 60.0), interiors=True)
    batches = [b for b in batches if (np.abs(b["pos"] - origin).max(1) < (900 if OUTDOORS else 90)).any()]
    heights = []
    for x in np.linspace(STAND[0] + 1, STAND[1] - 1, 7):
        for y in np.linspace(-5, 5, 7):
            at = to_map((x, y, 0))
            z = surface(batches, T, at[0], at[1], flag[2] + (3.0 if OUTDOORS else 0.5))
            if z is not None:
                heights.append(z)
    print("ground under the group: %d of 49 points, %.2f to %.2f, the flag at %.2f" % (
        len(heights), min(heights), max(heights), flag[2]))
    origin[2] = float(np.median(heights))
    if "face" in P:
        for b in batches:
            if "BANNERNEUTRALPOST" in b["name"].upper() and np.abs(b["pos"][:, :2].mean(0) - flag[:2]).max() < 1:
                about(b, TURNED)
    dropped = [b for b in batches if in_the_way(b)]
    for name in sorted({b["name"].split("\\")[-1] for b in dropped}):
        print("  left out, in the way:", name)
    gone = {b["key"] for b in dropped}
    batches = [b for b in batches if b["key"] not in gone]
    if not OUTDOORS:
        T = {}
    # the camera can only be placed once the ground is known
    E.CAMS[0]["eye"], E.CAMS[0]["target"] = to_map(EYE), to_map(TARGET)
    return T, batches


def level(p):
    """Flat where the group stands, and from there gently into the real ground."""
    out = np.maximum.reduce([STAND[0] - p[:, 0], p[:, 0] - STAND[1], np.abs(p[:, 1]) - STAND[2], np.zeros(len(p))])
    keep = np.clip(out / EDGE, 0, 1)
    p[:, 2] *= keep
    return p


# ------------------------------------------------------------------ the flag
load_flag = E.load_flag


def turned_flag(_at, model, _fpos, _flip, bone_base):
    """The flag in the group's space, on a bone of its own that turns it the way it stands in the map."""
    foot = to_group(flag)
    if not OUTDOORS:
        foot[2] = flag[2] - origin[2]
    bones, dur, parts = load_flag(np.zeros(3), model, tuple(foot), False, bone_base + 1)
    for b in bones:
        b["pivot"] = foot + (b["pivot"] - foot) * P["scale"]
        b["trans"] = E.scaled(b["trans"], P["scale"])
        b["parent"] = b["parent"] if b["parent"] >= 0 else bone_base
    for p in parts:
        p["pos"] = foot + (p["pos"] - foot) * P["scale"]
    half = (P["turn"] - way) / 2
    turn = tuple(E._q_pack(v) for v in (0.0, 0.0, math.sin(half), math.cos(half)))
    return [{"flags": 0, "parent": -1, "pivot": foot, "rot": (0, [0], [turn])}] + bones, dur, parts


# ------------------------------------------------------------------ the model
write_m2 = E.write_m2


def write_group(groups, textures, renderflags, colors, _origin, name, anim=None):
    out = []
    for i, g in enumerate(groups):
        g = dict(g)
        if g.get("bw") is None:                    # the flag is there already
            p = to_group(g["pos"])
            if i == len(groups) - 1 and OUTDOORS:
                p = level(p)
            g["pos"] = p.astype(np.float32)
            g["nrm"] = (np.asarray(g["nrm"], np.float64) @ axes.T).astype(np.float32)
        out.append(g)
    E.CAMS[0]["eye"], E.CAMS[0]["target"] = EYE, TARGET
    return write_m2(out, textures, renderflags, colors, np.zeros(3), name, anim=anim,
                    attachments=[(0, 0, 0), (-0.3, -1.5, 0)])


bake_chunk, sky_texture = bake.bake_chunk, E.sky_texture


def lighter_chunk(*a, **kw):
    return np.clip(bake_chunk(*a, **kw) * P["light"], 0, 1)


def grey_sky(*a, **kw):
    img = sky_texture(*a, **kw)
    if P["sky"] is None:
        return img
    shade = img.mean(2, keepdims=True)
    shade = 0.62 + 0.55 * (shade - shade.min()) / max(1e-6, float(np.ptp(shade)))
    return np.clip(np.array(P["sky"]) * shade, 0, 1)


EYE, TARGET = (7.5, 0.0, 1.7), (0.0, 0.0, 1.15)
VIEWS = [((4.0, 0.0, 1.0), (0.0, 0.0, 1.1)), (EYE, TARGET), ((CAMERA, 0.0, 2.6), (0.0, 0.0, 1.2)),
         ((CAMERA, 1.0, 2.6), (0.0, 1.0, 1.2))]

E.LIT = True
E.CHUNK_RES = 1024
E.OBJ_IDX_BUDGET, E.TER_IDX_BUDGET = P["room"]
E.bake.bake_chunk = lighter_chunk
E.sky_texture = grey_sky
E.load_flag = turned_flag
E.scene.load_scene = load_place
E.write_m2 = write_group
E.CAMS = [{"eye": (0.0, 0.0, 0.0), "target": (0.0, 0.0, 0.0), "fov": 0.95, "sway": (0.0, 0.0, 0.0), "period_ms": 60000}]
E.CAM = E.CAMS[0]
E.cam_positions = lambda: [(np.array(to_map(e)), {"target": to_map(t), "fov": 0.95}) for e, t in VIEWS]
E.FLAGS = [(P["model"], tuple(flag), False)]
FOLDER = "Interface\\Glues\\Models\\"
E.MODEL_NAME = "UI_Group" + NAMES[place] + side.capitalize()
E.GLUE_DIR = FOLDER + E.MODEL_NAME
SHARED = OUTDOORS and side == "horde"
E.ASSET_DIR = (FOLDER + "UI_Group" + NAMES[place] + "Alliance" if SHARED else E.GLUE_DIR) + "\\WSG"
E.STAGE = os.environ.get("ROSTER_STAGE", r"D:\mados-forever\art\charscreens")
E.SCRATCH = sys.argv[3] if len(sys.argv) > 3 else os.path.join(E.STAGE, "_preview", E.MODEL_NAME)

if __name__ == "__main__":
    E.main()
    if SHARED:
        shutil.rmtree(os.path.join(E.STAGE, *E.GLUE_DIR.split("\\"), "WSG"))
