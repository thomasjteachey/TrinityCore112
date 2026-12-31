"""Build the character screen's flag rooms, where all of an account's characters stand together.

    python flagroom.py horde|alliance [preview folder]

One static M2 per room (Interface\\Glues\\Models\\UI_FlagRoomHorde and ..Alliance), made by the login
scene's exporter: Warsong Gulch's own room with its flag waving behind the group. Model space is the
group's: attachment 0, the origin, is the place of the selected character, +x points at the camera and
+y to the right of the screen. The client places the characters around it and moves its own camera
(centurion-mados, WoW/Source/Glue/CharacterRoster.cpp); camera 0 is only the picture before that.

Both rooms are flat to within 0.2 yd where the group stands; that part is levelled so that nobody
sinks in or floats.
"""
import os
import sys

import numpy as np

side = sys.argv[1] if len(sys.argv) > 1 else "horde"
os.environ["WSG_SIDE"] = side
os.environ["WSG_VARIANT"] = "safe"
import export as E  # noqa: E402
import scene  # noqa: E402

# the flag's place, which way the room opens, and how far from the flag the selected character stands
ROOM = {"horde": ((916.0226, 1434.405, 345.413), 1.0, 12.5),
        "alliance": ((1540.423, 1481.325, 351.8284), -1.0, 13.0)}
FLOOR = 0.13                     # over the flag's own height, both rooms
CAMERA = 10.5                    # farthest the client's camera goes from the selected character
STAND = (-6.5, 3.0, 9.0)         # levelled: x from, x to, half width in y

flag, way, front = ROOM[side]
# the flag stands beside the selected character on the screen, not behind them, and half as big again
FLAG_BESIDE, FLAG_SCALE = 1.9, 1.6
origin = np.array(flag) + np.array([way * front, -way * FLAG_BESIDE, FLOOR])
turn = np.diag([way, way, 1.0])
NAME = "UI_FlagRoom" + side.capitalize()


def to_room(batch):
    b = dict(batch)
    b["pos"] = ((batch["pos"].astype(np.float64) - origin) @ turn).astype(np.float32)
    b["nrm"] = (batch["nrm"].astype(np.float64) @ turn).astype(np.float32)
    if b["kind"] == "wmo":
        p = b["pos"]
        level = ((np.abs(p[:, 2]) < 0.3) & (b["nrm"][:, 2] > 0.7) & (p[:, 0] > STAND[0]) & (p[:, 0] < STAND[1])
                 & (np.abs(p[:, 1]) < STAND[2]))
        b["pos"][level, 2] = 0.0
    return b


load_scene = scene.load_scene


def load_room(*args, **kw):
    _T, batches = load_scene(*args, **kw)
    near = [b for b in batches if (np.abs(b["pos"] - origin).max(1) < 90).any()]
    return {}, [to_room(b) for b in near]


load_flag = E.load_flag


def big_flag(at, model, fpos, flip, bone_base):
    bones, dur, parts = load_flag(at, model, fpos, flip, bone_base)
    foot = np.array(fpos)
    for b in bones:
        b["pivot"] = foot - at + (b["pivot"] - (foot - at)) * FLAG_SCALE
        b["trans"] = E.scaled(b["trans"], FLAG_SCALE)
    for p in parts:
        p["pos"] = foot + (p["pos"] - foot) * FLAG_SCALE
    return bones, dur, parts


write_m2 = E.write_m2
E.LIT = True
E.load_flag = big_flag
E.scene.load_scene = load_room
E.write_m2 = lambda *a, **kw: write_m2(*a, attachments=[(0, 0, 0), (-0.3, -1.5, 0)], **kw)
E.CAMS = [{"eye": (0.0, 0.0, 0.0), "target": (0.0, 0.0, 0.0), "fov": 0.95, "sway": (0.0, 0.0, 0.0),
           "period_ms": 60000}]
E.CAM = E.CAMS[0]
EYE, TARGET = (7.5, 0.0, 1.7), (0.0, 0.0, 1.15)
# what has to be in the model: everything seen from the nearest to the farthest place of the camera
VIEWS = [((4.0, 0.0, 1.0), (0.0, 0.0, 1.1)), (EYE, TARGET), ((CAMERA, 0.0, 2.6), (0.0, 0.0, 1.2))]
E.cam_positions = lambda: [(np.array(e), {"target": t, "fov": 0.95}) for e, t in VIEWS]
E.FLAGS = [(E.FLAGS[0][0], tuple((np.array(flag) - origin) @ turn), False)]
E.GLUE_DIR = "Interface\\Glues\\Models\\" + NAME
E.ASSET_DIR = E.GLUE_DIR + "\\WSG"
E.MODEL_NAME = NAME
E.STAGE = os.environ.get("ROSTER_STAGE", r"D:\mados-forever\art\roster")
E.SCRATCH = sys.argv[2] if len(sys.argv) > 2 else os.path.join(E.STAGE, "_preview")


def camera_tracks():
    """The exporter measures everything from its camera; here the group's place is the origin."""
    E.CAMS[0]["eye"], E.CAMS[0]["target"] = EYE, TARGET


if __name__ == "__main__":
    # main() takes CAM["eye"] as the model's origin, so it stays zero until the model is written
    inner = E.write_m2

    def write(*a, **kw):
        camera_tracks()
        return inner(*a, **kw)
    E.write_m2 = write
    E.main()
