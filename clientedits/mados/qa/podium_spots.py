"""Where a victory podium can stand on a battleground map: flat, clear ground with room for the camera in front.

    python podium_spots.py <folder with the map's .mmtile files> <map id> <x> <y> [yards around it] [how many] [ceiling]

Prints the best places around x y, the nearest first: x, y, z and the way the podium faces, then how much the ground
rises and falls under it and on the way to the camera. Of several floors it is the highest one below the ceiling, a
height on the map: without one that may be a roof. The ground is what the navigation
mesh says can be walked on, so trees, fences and houses are left out. One of the lines goes into SpotOf() in
BattlegroundPodium.cpp; look at it in the game before it stays.
"""
import glob
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "arenas", "topdown"))
from navmesh import Tile, world  # noqa: E402

CELL = 1.0
HALF_WIDTH, BEHIND, FRONT = 6.0, 3.0, 3.0       # the podium and the banners beside it
VIEW, VIEW_HALF_WIDTH = 13.0, 5.0               # from the podium to the camera
LEVEL, VIEW_LEVEL = 0.45, 1.6                   # how much the ground may rise and fall


def heights(files, low, high, ceiling):
    """The highest walkable height of every cell between two corners, not a number where nobody can walk."""
    corners = []
    for tile in map(Tile, files):
        for vertices, _, _, area, kind in tile.polys:
            c = np.array([world(v) for v in tile.verts[list(vertices)]])
            # no off-mesh connections, no NAV_AREA_WATER and NAV_AREA_MAGMA_SLIME
            if kind != 1 and area not in (8, 9) and (c[:, :2].max(axis=0) > low).all() and (c[:, :2].min(axis=0) < high).all() and c[:, 2].max() < ceiling:
                corners.append(c)
    size = np.ceil((high - low) / CELL).astype(int) + 1
    grid = np.full(size, np.nan)
    for c in corners:
        for k in range(1, len(c) - 1):
            a, b, d = c[0], c[k], c[k + 1]
            det = (b[0] - a[0]) * (d[1] - a[1]) - (d[0] - a[0]) * (b[1] - a[1])
            if abs(det) < 1e-6:
                continue
            three = np.array([a, b, d])
            i0, j0 = np.maximum(np.floor((three[:, :2].min(axis=0) - low) / CELL).astype(int), 0)
            i1, j1 = np.minimum(np.ceil((three[:, :2].max(axis=0) - low) / CELL).astype(int) + 1, size)
            x = (np.arange(i0, i1) * CELL + low[0])[:, None]
            y = (np.arange(j0, j1) * CELL + low[1])[None, :]
            u = ((x - a[0]) * (d[1] - a[1]) - (d[0] - a[0]) * (y - a[1])) / det
            v = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / det
            inside = (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6)
            z = a[2] + u * (b[2] - a[2]) + v * (d[2] - a[2])
            part = grid[i0:i1, j0:j1]
            part[inside] = np.fmax(part[inside], z[inside])
    return grid


def box(facing, front, back, half):
    """The cells of a rectangle in front of and behind a point, as offsets."""
    ahead, side = np.meshgrid(np.arange(-back, front + CELL, CELL), np.arange(-half, half + CELL, CELL))
    x = ahead * math.cos(facing) - side * math.sin(facing)
    y = ahead * math.sin(facing) + side * math.cos(facing)
    return np.unique(np.round(np.stack([x.ravel(), y.ravel()], axis=1) / CELL).astype(int), axis=0)


def spread(grid, cells):
    """How much the ground rises and falls over these cells around every cell; infinite where one is missing."""
    pad = int(np.abs(cells).max()) + 1
    wide = np.pad(grid, pad, constant_values=np.nan)
    high = np.full(grid.shape, -np.inf)
    low = np.full(grid.shape, np.inf)
    for i, j in cells:
        part = wide[pad + i:pad + i + grid.shape[0], pad + j:pad + j + grid.shape[1]]
        high, low = np.maximum(high, part), np.minimum(low, part)
    result = high - low
    result[np.isnan(result)] = np.inf
    return result


def main():
    folder, map_id = sys.argv[1], int(sys.argv[2])
    near = np.array([float(sys.argv[3]), float(sys.argv[4])])
    around = float(sys.argv[5]) if len(sys.argv) > 5 else 60.0
    count = int(sys.argv[6]) if len(sys.argv) > 6 else 6
    ceiling = float(sys.argv[7]) if len(sys.argv) > 7 else math.inf
    low = near - around - VIEW
    grid = heights(sorted(glob.glob(os.path.join(folder, "%03d[0-9][0-9][0-9][0-9].mmtile" % map_id))), low, near + around + VIEW, ceiling)
    found = []
    for step in range(8):
        facing = step * math.pi / 4
        level = spread(grid, box(facing, FRONT, BEHIND, HALF_WIDTH))
        view = spread(grid, box(facing, VIEW, 0.0, VIEW_HALF_WIDTH))
        for i, j in np.argwhere((level <= LEVEL) & (view <= VIEW_LEVEL)):
            place = low + np.array([i, j]) * CELL
            away = np.hypot(*(place - near))
            found.append((away + 20 * level[i, j] + 4 * view[i, j], place, grid[i, j], facing, level[i, j], view[i, j]))
    found.sort(key=lambda f: f[0])
    shown = []
    for _, place, z, facing, level, view in found:
        if len(shown) == count:
            break
        if any(np.hypot(*(place - other)) < 12 for other in shown):
            continue
        shown.append(place)
        print("%4d  %9.2f %9.2f %8.2f  faces %4.2f  level %.2f  view %.2f" % (map_id, place[0], place[1], z, facing, level, view))
    if not shown:
        print("%4d  nowhere" % map_id)


if __name__ == "__main__":
    main()
