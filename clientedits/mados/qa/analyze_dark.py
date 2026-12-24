"""Compare QA screenshots: how much of the scene went dark between two shots.

python analyze_dark.py <run dir> <baseline a> <baseline b> <after> [<after> ...]
Shots are named by their order in the run (01.tga, 02.tga, ...). The two baselines give the
noise floor (idle animation, particles); each later shot is compared with baseline a. The frame
is cut into 32 px tiles; a tile "went dark" when its mean luma was at least 12 and dropped below
45% of the baseline. Tiles, not a whole-frame share, so one small black model is enough.
Also writes <run dir>/compare-<after>.png (baseline left, after right) to look at.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def luma(path):
    img = np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)
    return img, 0.299 * img[..., 0] + 0.587 * img[..., 1] + 0.114 * img[..., 2]


TILE = 32


def tiles(l):
    h, w = (l.shape[0] // TILE) * TILE, (l.shape[1] // TILE) * TILE
    return l[:h, :w].reshape(h // TILE, TILE, w // TILE, TILE).mean(axis=(1, 3))


def dark_tiles(base, other, stable=None):
    tb, to = tiles(base), tiles(other)
    dark = (tb >= 12.0) & (to < 0.45 * tb)
    if stable is not None:
        dark &= stable
    return int(dark.sum())


def stable_tiles(a, b):
    """Tiles whose mean luma moved less than 20% between the two baselines (no idle animation)."""
    ta, tb = tiles(a), tiles(b)
    return np.abs(ta - tb) <= 0.2 * np.maximum(ta, 1.0)


def main():
    run = Path(sys.argv[1])
    a, b, *after = sys.argv[2:]
    img_a, la = luma(run / f"{a}.tga")
    _, lb = luma(run / f"{b}.tga")
    floor = dark_tiles(la, lb)
    stable = stable_tiles(la, lb)
    print(f"noise floor {a} vs {b}: {floor} tile(s); {int((~stable).sum())} moving tile(s) left out")
    worst = 0
    for name in after:
        img, l = luma(run / f"{name}.tga")
        n = dark_tiles(la, l, stable)
        worst = max(worst, n)
        print(f"{a} vs {name}: {n} tile(s) went dark")
        pair = np.concatenate([img_a, img], axis=1).astype(np.uint8)
        Image.fromarray(pair).resize((pair.shape[1] // 2, pair.shape[0] // 2)).save(run / f"compare-{name}.png")
    verdict = "DARKENED" if worst >= 3 else "OK"
    print(f"verdict: {verdict} (worst {worst} steady tile(s) went dark)")


if __name__ == "__main__":
    main()
