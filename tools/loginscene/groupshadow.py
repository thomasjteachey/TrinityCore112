"""Build the soft shadow under each character of the character screen's group (Interface\\Glues\\Models\\UI_FlagRoomShadow).

    python groupshadow.py

One quad two yards wide on the floor, with a round shadow in its alpha: the glue screens cast no shadows, and without
one the characters seem to float. The client places and scales it (centurion-mados, CharacterRoster.cpp).
"""
import os

import numpy as np

import export as E

NAME = "UI_FlagRoomShadow"
FOLDER = "Interface\\Glues\\Models\\" + NAME
STAGE = os.environ.get("ROSTER_STAGE", r"D:\mados-forever\art\roster")
SIZE, DARKEST = 64, 150


def blp_alpha(alpha):
    """An uncompressed BLP2: black, with eight bits of alpha."""
    import struct
    levels, size = [], alpha.shape[0]
    while True:
        levels.append(np.zeros(alpha.size, np.uint8).tobytes() + alpha.astype(np.uint8).tobytes())
        if size == 1:
            break
        alpha = alpha.reshape(size // 2, 2, size // 2, 2).mean((1, 3))
        size //= 2
    offsets, at = [], 148 + 1024
    for level in levels:
        offsets.append(at)
        at += len(level)
    fill = [0] * (16 - len(levels))
    head = struct.pack("<4sI4B2I", b"BLP2", 1, 1, 8, 8, 1, SIZE, SIZE)
    head += struct.pack("<16I", *offsets, *fill) + struct.pack("<16I", *map(len, levels), *fill)
    return head + b"\0" * 1024 + b"".join(levels)


def main():
    out = os.path.join(STAGE, *FOLDER.split("\\"))
    os.makedirs(out, exist_ok=True)
    y, x = np.mgrid[0:SIZE, 0:SIZE] * 2.0 / (SIZE - 1) - 1.0
    edge = np.clip(1.0 - np.hypot(x, y), 0.0, 1.0)
    alpha = DARKEST * edge * edge * (3 - 2 * edge)
    quad = dict(pos=np.array([(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)], np.float64),
                nrm=np.array([(0, 0, 1)] * 4, np.float64), uv=np.array([(0, 0), (1, 0), (1, 1), (0, 1)], np.float64),
                idx=np.array([(0, 1, 2), (0, 2, 3)]), tex=0, rf=0, color=0)
    # unlit, unfogged, both sides, writes no depth; alpha blended
    m2, skin = E.write_m2([quad], [(FOLDER + "\\Shadow.blp", 0)], [(0x1 | 0x2 | 0x4 | 0x10, 2)], [np.ones(3)], np.zeros(3), NAME)
    for name, data in ((NAME + ".m2", m2), (NAME + "00.skin", skin), ("Shadow.blp", blp_alpha(alpha))):
        with open(os.path.join(out, name), "wb") as file:
            file.write(data)
        print(name, len(data))


main()
