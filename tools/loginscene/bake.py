"""Bake terrain chunks to plain RGB: texture splat, vertex colour, shadow, sun."""
import numpy as np
from PIL import Image

import wowdata as W

SUN = np.array([0.25, 0.70, 0.67])           # direction TO the sun (world): high, from the west
SUN = SUN / np.linalg.norm(SUN)
# ambient + sun peaks just over 1.0: objects are lit through M2 colours, which
# cannot brighten a texture, so terrain is kept in the same range
SUN_COL = np.array([0.66, 0.61, 0.52], np.float32)
AMB_COL = np.array([0.42, 0.45, 0.52], np.float32)


def resize(a, n):
    """Bilinear resize of an HxW(xC) float array to n x n (cell-centred)."""
    im = Image.fromarray(a.astype(np.float32)) if a.ndim == 2 else None
    if im is not None:
        return np.asarray(im.resize((n, n), Image.BILINEAR), np.float32)
    return np.stack([resize(a[..., k], n) for k in range(a.shape[2])], -1)


def _tiled(tex, n, repeats=8):
    """Texture tiled `repeats` times over n px (resampled per repeat)."""
    per = max(1, n // repeats)
    t = tex[..., :3]
    im = Image.fromarray((t * 255).astype(np.uint8))
    im = im.resize((per, per), Image.LANCZOS if per < t.shape[0] else Image.BICUBIC)
    a = np.asarray(im, np.float32) / 255.0
    a = np.tile(a, (repeats, repeats, 1))
    if a.shape[0] != n:
        a = resize(a, n)
    return a


def chunk_normals(c):
    """Per outer-vertex normals (9x9) from the height grid."""
    _xs, _ys, outer, _inner = W.chunk_grid(c)
    gx = np.gradient(outer, W.UNIT, axis=0)   # d h / d row  (row = -X)
    gy = np.gradient(outer, W.UNIT, axis=1)   # d h / d col  (col = -Y)
    n = np.stack([gx, gy, np.ones_like(outer)], -1)   # -dh/dX = +gx
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def bake_chunk(c, mtex, n, sun=True, shadow_strength=0.45, normals=None):
    """n x n RGB float image of one chunk, rows = -X, cols = -Y."""
    out = None
    for li, (tid, lflags, _aofs, _eff) in enumerate(c.layers):
        tex = W.texture(mtex[tid], 512)
        if tex is None:
            continue
        layer = _tiled(tex, n)
        if li == 0 or out is None:
            out = layer
        else:
            a = resize(c.alpha[li - 1], n)[..., None]
            out = out * (1 - a) + layer * a
    if out is None:
        out = np.full((n, n, 3), 0.4, np.float32)
    if c.mccv is not None:
        outer = np.array([c.mccv[r * 17 + k] for r in range(9) for k in range(9)]).reshape(9, 9, 3)
        out = out * resize(outer, n)
    if sun:
        nrm = normals if normals is not None else chunk_normals(c)
        ndl = np.clip(nrm @ SUN, 0, 1)
        light = resize(ndl, n)
        if c.shadow is not None:
            light = light * (1 - shadow_strength * resize(c.shadow, n))
        out = out * (AMB_COL + SUN_COL * light[..., None])
    return np.clip(out, 0, 1)
