#!/usr/bin/env python3
"""Draw the emblems players spray on walls and floors in Mados.

Every emblem is drawn by this script from curves and polygons; no pixels come from anywhere else.
They look like stencils: flat colours, a dark rim, thin patches where the paint did not take, and
a soft cloud of overspray with a few loose drops.

It writes

  <out>/Emblem01.blp ... Emblem12.blp   256 x 256, DXT5 with mipmaps (a TGA would get none and
                                        shimmer at a distance)
  <out>/Mask.blp                        the sprayed edge and grain the client lays over a WoW icon
  <out>/Spray.wav                       the hiss of the can, made here from noise
  the --sheet picture                   all of them on stone, grass and wood, to look at

usage: build_sprays_art.py <out dir> [--sheet <png>]

<out dir> mirrors the MPQ path: ...\\Interface\\Centurion\\Sprays. The BLPs go into the Mados
patch-R there. The numbers are the emblem numbers of the wire protocol (Sprays.h of the server,
Sprays.cpp of the client): add new ones at the end, never renumber.
"""
import argparse
import io
import math
import os
import struct
import wave

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

SIZE = 256          # texture size
SCALE = 4           # drawn this much bigger, then shrunk
ICON_HALF = 0.80    # how much of the picture a WoW icon fills (kIconFill in the client's Sprays.cpp)
FULL = SIZE * SCALE
FIT = 0.94          # room for the rim and the overspray inside the border

INK = (0.07, 0.06, 0.07)
BONE = (0.80, 0.77, 0.68)
RED = (0.66, 0.09, 0.08)
DARK_RED = (0.38, 0.05, 0.05)
GOLD = (0.83, 0.60, 0.13)
DARK_GOLD = (0.55, 0.34, 0.07)
ORANGE = (0.86, 0.36, 0.06)
YELLOW = (0.90, 0.74, 0.22)
BLUE = (0.16, 0.45, 0.80)
PALE_BLUE = (0.62, 0.80, 0.90)
GREEN = (0.24, 0.58, 0.22)
PALE_GREEN = (0.55, 0.76, 0.38)
STEEL = (0.62, 0.66, 0.70)
DARK_STEEL = (0.34, 0.37, 0.42)
WOOL = (0.82, 0.80, 0.76)
PINK = (0.78, 0.42, 0.44)
BROWN = (0.42, 0.24, 0.11)
PURPLE = (0.45, 0.20, 0.62)


# ---------------------------------------------------------------- drawing: -1..1 across, y up

def to_pixels(points):
    return [((x * FIT + 1) * FULL / 2, (1 - y * FIT) * FULL / 2) for x, y in points]


class Stencil:
    """One paint mask."""

    def __init__(self):
        self.image = Image.new('L', (FULL, FULL), 0)
        self.draw = ImageDraw.Draw(self.image)

    def poly(self, points, value=255):
        self.draw.polygon(to_pixels(points), fill=value)
        return self

    def disc(self, x, y, rx, ry=None, value=255):
        ry = rx if ry is None else ry
        (x0, y0), (x1, y1) = to_pixels([(x - rx, y + ry), (x + rx, y - ry)])
        self.draw.ellipse([x0, y0, x1, y1], fill=value)
        return self

    def line(self, points, width, value=255):
        """A round-ended stroke."""
        pixels = to_pixels(points)
        half = width * FULL / 4
        self.draw.line(pixels, fill=value, width=max(1, int(round(half * 2))), joint='curve')
        for x, y in (pixels[0], pixels[-1]):
            self.draw.ellipse([x - half, y - half, x + half, y + half], fill=value)
        return self

    def curve(self, points, value=255, closed=True):
        return self.poly(spline(points, closed), value)

    def mask(self):
        return np.asarray(self.image, dtype=np.float32) / 255.0


def spline(points, closed=True, steps=14):
    """Catmull-Rom through the points."""
    count = len(points)
    out = []
    for i in range(count if closed else count - 1):
        if closed:
            p = [points[(i + k - 1) % count] for k in range(4)]
        else:
            p = [points[min(max(i + k - 1, 0), count - 1)] for k in range(4)]
        for s in range(steps):
            t = s / steps
            out.append(tuple(
                0.5 * (2 * p[1][a] + (p[2][a] - p[0][a]) * t
                       + (2 * p[0][a] - 5 * p[1][a] + 4 * p[2][a] - p[3][a]) * t * t
                       + (3 * p[1][a] - p[0][a] - 3 * p[2][a] + p[3][a]) * t ** 3)
                for a in (0, 1)))
    if not closed:
        out.append(points[-1])
    return out


def turned(points, degrees, x=0.0, y=0.0):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    return [(x + px * c - py * s, y + px * s + py * c) for px, py in points]


def mirrored(points):
    return [(-x, y) for x, y in points]


def arc(x, y, rx, ry, start, end, steps=24):
    return [(x + rx * math.cos(math.radians(start + (end - start) * i / steps)),
             y + ry * math.sin(math.radians(start + (end - start) * i / steps)))
            for i in range(steps + 1)]


# ---------------------------------------------------------------- the emblems
# Each returns (layers bottom to top as (colour, mask), colour of the overspray).

def skull():
    head = Stencil()
    head.curve([(0, .74), (.36, .66), (.56, .38), (.55, .06), (.40, -.16), (.30, -.30),
                (-.30, -.30), (-.40, -.16), (-.55, .06), (-.56, .38), (-.36, .66)])
    head.poly([(-.29, -.18), (.29, -.18), (.26, -.62), (-.26, -.62)])
    shade = Stencil()
    shade.curve([(.30, .66), (.56, .38), (.55, .06), (.40, -.16), (.30, -.28), (.30, -.10),
                 (.40, .10), (.42, .36)])
    holes = Stencil()
    for side in (-1, 1):
        eye = [(.09, .12), (.17, .28), (.36, .28), (.43, .12), (.36, -.04), (.19, -.06)]
        holes.curve([(side * x, y) for x, y in eye])
        holes.poly([(side * .02, -.10), (side * .10, -.24), (side * .015, -.22)])
    for x in (-.15, 0, .15):
        holes.line([(x, -.42), (x, -.66)], .045)
    holes.line([(-.27, -.42), (.27, -.42)], .035)
    return [(BONE, head), (tuple(c * .72 for c in BONE), shade), (INK, holes)], BONE


def swords():
    blades, edges, grips, guards = Stencil(), Stencil(), Stencil(), Stencil()
    for side in (1, -1):
        def place(points):
            points = turned(points, -42)
            return points if side > 0 else mirrored(points)
        blades.poly(place([(-.075, -.38), (.075, -.38), (.075, .74), (0, .94), (-.075, .74)]))
        edges.poly(place([(0, -.38), (.075, -.38), (.075, .74), (0, .94)]))
        guards.poly(place([(-.26, -.48), (-.22, -.36), (.22, -.36), (.26, -.48)]))
        grips.line(place([(0, -.48), (0, -.74)]), .10)
        x, y = place([(0, -.80)])[0]
        guards.disc(x, y, .085)
    return [(BROWN, grips), (STEEL, blades), (DARK_STEEL, edges), (GOLD, guards)], RED


def crown():
    body = Stencil()
    body.poly([(-.62, -.36), (.62, -.36), (.76, .36), (.40, .06), (.24, .52), (0, .10),
               (-.24, .52), (-.40, .06), (-.76, .36)])
    body.poly([(-.62, -.58), (.62, -.58), (.62, -.38), (-.62, -.38)])
    for x, y in ((-.76, .42), (-.24, .60), (.24, .60), (.76, .42)):
        body.disc(x, y, .085)
    shade = Stencil()
    shade.poly([(-.62, -.36), (.62, -.36), (.64, -.26), (-.64, -.26)])
    shade.poly([(-.62, -.58), (.62, -.58), (.62, -.52), (-.62, -.52)])
    gems = Stencil()
    for x in (-.36, .36):
        gems.poly([(x, -.38), (x + .09, -.48), (x, -.58), (x - .09, -.48)])
    gems.disc(0, -.48, .085)
    gems.poly([(0, -.02), (.09, -.13), (0, -.24), (-.09, -.13)])
    return [(GOLD, body), (DARK_GOLD, shade), (RED, gems)], GOLD


def flame():
    outer = Stencil().curve([
        (.02, .88), (.18, .52), (.44, .26), (.40, .44), (.58, .14), (.60, -.22), (.42, -.58),
        (0, -.74), (-.42, -.58), (-.60, -.20), (-.50, .18), (-.38, .36), (-.34, .10), (-.12, .42)])
    middle = Stencil().curve([
        (.04, .40), (.20, .12), (.38, -.12), (.36, -.42), (0, -.66), (-.36, -.44), (-.38, -.14),
        (-.24, .02), (-.18, -.08), (-.06, .16)])
    core = Stencil().curve([
        (.02, .02), (.14, -.20), (.20, -.42), (0, -.60), (-.20, -.44), (-.16, -.24), (-.06, -.18)])
    return [(RED, outer), (ORANGE, middle), (YELLOW, core)], ORANGE


def lightning():
    bolt = Stencil().poly([(.18, .90), (-.52, -.06), (-.08, -.06), (-.30, -.88), (.54, .18),
                           (.10, .18), (.42, .90)])
    shine = Stencil().poly([(.18, .90), (-.52, -.06), (-.34, -.06), (.28, .80)])
    return [(BLUE, bolt), (PALE_BLUE, shine)], BLUE


def broken_heart():
    outline = [(0, .34), (.20, .62), (.50, .66), (.72, .42), (.70, .10), (.42, -.30), (0, -.72),
               (-.42, -.30), (-.70, .10), (-.72, .42), (-.50, .66), (-.20, .62)]
    heart = Stencil().curve(outline)
    shade = Stencil().curve([(.62, .56), (.74, .36), (.68, .06), (.42, -.30), (.02, -.70),
                             (.34, -.18), (.54, .14)])
    crack = Stencil().poly([(.06, .72), (-.14, .26), (.10, .08), (-.12, -.16), (.06, -.34),
                            (-.02, -.80), (.02, -.80), (.18, -.30), (.04, -.14), (.26, .10),
                            (.02, .28), (.16, .72)])
    clear = [(RED, heart), (DARK_RED, shade)]
    return clear, RED, crack


def paw():
    pads = Stencil()
    pads.curve([(0, .10), (.26, .02), (.50, -.28), (.46, -.60), (.18, -.62), (0, -.54),
                (-.18, -.62), (-.46, -.60), (-.50, -.28), (-.26, .02)])
    for side in (-1, 1):
        pads.poly(spline(turned([(0, .22), (.13, .06), (.11, -.14), (0, -.20), (-.11, -.14),
                                 (-.13, .06)], -side * 8, side * .22, .42)))
        pads.poly(spline(turned([(0, .19), (.12, .05), (.10, -.12), (0, -.18), (-.10, -.12),
                                 (-.12, .05)], -side * 30, side * .58, .16)))
    claws = Stencil()
    for side in (-1, 1):
        claws.poly(turned([(-.055, 0), (.055, 0), (0, .20)], -side * 8, side * .255, .68))
        claws.poly(turned([(-.05, 0), (.05, 0), (0, .18)], -side * 30, side * .70, .36))
    return [(PURPLE, pads), (BONE, claws)], PURPLE


def laughing():
    face = Stencil().disc(0, 0, .74)
    shade = Stencil()
    shade.poly(arc(0, 0, .74, .74, -80, 40) + arc(-.12, .08, .72, .72, 40, -80))
    marks = Stencil()
    for side in (-1, 1):
        marks.line(spline([(side * .14, .16), (side * .30, .34), (side * .46, .16)], False), .075)
    marks.poly(arc(0, -.08, .48, .48, 180, 360) + [(.48, -.02), (-.48, -.02)])
    teeth = Stencil().poly([(-.40, -.07), (.40, -.07), (.36, -.20), (-.36, -.20)])
    tongue = Stencil().poly(arc(0, -.50, .24, .15, 0, 180) + arc(0, -.44, .26, .10, 180, 360))
    tears = Stencil()
    for side in (-1, 1):
        tears.curve([(side * .50, .12), (side * .72, -.02), (side * .80, -.20), (side * .66, -.30),
                     (side * .54, -.16)])
    return [(YELLOW, face), (DARK_GOLD, shade), (INK, marks), (BONE, teeth), (RED, tongue),
            (BLUE, tears)], YELLOW


def snowflake():
    flake = Stencil()
    for k in range(6):
        angle = 60 * k
        flake.line(turned([(0, 0), (0, .80)], angle), .10)
        for y, size in ((.34, .20), (.56, .16)):
            for side in (-1, 1):
                flake.line(turned([(0, y), (side * size, y + size * .72)], angle), .075)
    middle = Stencil()
    middle.poly([(.17 * math.cos(math.radians(60 * k)), .17 * math.sin(math.radians(60 * k)))
                 for k in range(6)])
    return [(PALE_BLUE, flake), (BLUE, middle)], PALE_BLUE


def murloc():
    fins = Stencil()
    fins.curve([(0, .86), (.12, .60), (.10, .40), (-.10, .40), (-.16, .62)])
    for side in (-1, 1):
        fins.poly([(side * x, y) for x, y in
                   [(.44, .16), (.92, .44), (.80, .10), (.94, -.10), (.74, -.18), (.72, -.42),
                    (.44, -.26)]])
    head = Stencil().curve([(0, .56), (.34, .50), (.56, .22), (.62, -.14), (.50, -.48), (0, -.66),
                            (-.50, -.48), (-.62, -.14), (-.56, .22), (-.34, .50)])
    belly = Stencil().curve([(0, -.02), (.34, -.06), (.50, -.22), (.42, -.46), (0, -.60),
                             (-.42, -.46), (-.50, -.22), (-.34, -.06)])
    mouth = Stencil().curve([(-.44, -.16), (0, -.10), (.44, -.16), (.34, -.42), (0, -.50),
                             (-.34, -.42)])
    teeth = Stencil()
    for x in (-.32, -.16, 0, .16, .32):
        teeth.poly([(x - .06, -.135), (x + .06, -.135), (x, -.25)])
    for x in (-.22, -.07, .08, .23):
        teeth.poly([(x - .05, -.45), (x + .05, -.45), (x, -.34)])
    eyes, pupils = Stencil(), Stencil()
    for side in (-1, 1):
        eyes.disc(side * .28, .24, .19)
        pupils.disc(side * .25, .22, .085)
    return [(ORANGE, fins), (GREEN, head), (PALE_GREEN, belly), (INK, mouth), (BONE, teeth),
            (YELLOW, eyes), (INK, pupils)], GREEN


def sheep():
    legs = Stencil()
    for x in (-.42, -.24, .16, .34):
        legs.line([(x, -.30), (x, -.68)], .10)
    wool = Stencil()
    for x, y, r in ((-.52, -.02, .22), (-.42, .26, .24), (-.14, .38, .25), (.16, .34, .25),
                    (.36, .12, .24), (.36, -.16, .22), (.10, -.28, .24), (-.20, -.30, .24),
                    (-.44, -.22, .22), (-.06, .02, .42)):
        wool.disc(x, y, r)
    shade = Stencil()
    for x, y in ((-.36, .04), (-.06, .16), (.10, -.12), (-.24, -.18)):
        shade.line(arc(x, y, .12, .11, 200, 350), .045)
    head = Stencil()
    head.poly(spline(turned([(0, .26), (.17, .16), (.18, -.10), (.09, -.27), (-.09, -.27),
                             (-.18, -.10), (-.17, .16)], 18, .62, .16)))
    ears = Stencil()
    ears.poly(spline(turned([(0, 0), (.18, .07), (.26, -.02), (.14, -.10)], -12, .74, .28)))
    ears.poly(spline(turned([(0, 0), (-.18, .05), (-.26, -.06), (-.14, -.12)], 24, .48, .34)))
    tuft = Stencil().disc(.50, .42, .12).disc(.62, .44, .11)
    eyes, pupils = Stencil(), Stencil()
    for x, y in ((.53, .20), (.71, .23)):
        eyes.disc(x, y, .062)
        pupils.disc(x + .014, y - .004, .03)
    nose = Stencil().line([(.655, -.02), (.72, .00)], .04)
    return [(INK, legs), (WOOL, wool), (tuple(c * .74 for c in WOOL), shade), (PINK, ears),
            (BROWN, head), (WOOL, tuft), (BONE, eyes), (INK, pupils), (INK, nose)], WOOL


def bomb():
    ball = Stencil().disc(-.10, -.18, .56)
    cap = Stencil().poly(turned([(-.17, -.10), (.17, -.10), (.17, .12), (-.17, .12)], -38, .27, .30))
    shine = Stencil()
    shine.poly(arc(-.10, -.18, .44, .44, 100, 170) + arc(-.10, -.18, .33, .33, 170, 100))
    fuse = Stencil().line(spline([(.33, .38), (.46, .58), (.62, .56), (.68, .46)], False), .06)
    spark = Stencil()
    spark.poly([(.70 + (.27 if k % 2 == 0 else .10) * math.sin(math.radians(36 * k + 8)),
                 .46 + (.27 if k % 2 == 0 else .10) * math.cos(math.radians(36 * k + 8)))
                for k in range(10)])
    core = Stencil().disc(.70, .46, .075)
    grin = Stencil()
    for side in (-1, 1):
        grin.poly([(-.10 + side * .10, .00), (-.10 + side * .32, .10), (-.10 + side * .28, -.10)])
    grin.poly(spline([(-.40, -.26), (-.10, -.36), (.20, -.26), (.10, -.52), (-.10, -.58),
                      (-.30, -.52)]))
    return [(BROWN, fuse), (DARK_STEEL, ball), (STEEL, shine), (STEEL, cap), (ORANGE, spark),
            (YELLOW, core), (YELLOW, grin)], ORANGE


EMBLEMS = [skull, swords, crown, flame, lightning, broken_heart, paw, laughing, snowflake, murloc,
           sheep, bomb]


# ---------------------------------------------------------------- the paint

def noise(rng, scale, octaves=4):
    """Smooth noise in 0..1 at the drawing size."""
    total = np.zeros((SIZE, SIZE), np.float32)
    weight = 0.0
    for octave in range(octaves):
        cells = max(2, int(scale * 2 ** octave))
        grid = rng.random((cells + 3, cells + 3)).astype(np.float32)
        layer = ndimage.zoom(grid, SIZE / cells, order=3)[:SIZE, :SIZE]
        total += layer * 0.5 ** octave
        weight += 0.5 ** octave
    total /= weight
    low, high = np.percentile(total, (1, 99))
    return np.clip((total - low) / (high - low), 0, 1)


def shrink(mask):
    return mask.reshape(SIZE, SCALE, SIZE, SCALE).mean((1, 3))


def smooth(edge0, edge1, value):
    t = np.clip((value - edge0) / (edge1 - edge0), 0, 1)
    return t * t * (3 - 2 * t)


def coat(rng, figure):
    """How the paint of a figure takes: (brightness, alpha, overspray around it)."""
    # uneven paint: brighter and duller patches, and small places where it did not take
    patches = noise(rng, 5)
    grain = noise(rng, 48, 3)
    bright = (0.90 + 0.18 * patches) * (0.95 + 0.10 * grain)
    worn = smooth(0.80, 0.98, 0.62 * noise(rng, 26, 3) + 0.38 * noise(rng, 7))
    alpha = figure * (0.95 - 0.55 * worn) * (0.92 + 0.08 * grain)

    # overspray: a thin cloud that hugs the figure, broken up by grain, and loose drops
    around = ndimage.distance_transform_edt(figure < 0.5)
    cloud = np.exp(-around / 11.0) * (0.16 + 0.34 * smooth(0.35, 0.9, grain)) * (0.5 + 0.5 * patches)
    drops = np.zeros((SIZE, SIZE), np.float32)
    yy, xx = np.mgrid[0:SIZE, 0:SIZE].astype(np.float32)
    placed = 0
    while placed < 42:
        x, y = rng.integers(10, SIZE - 10, 2)
        away = around[y, x]
        if not 5 < away < 34 or rng.random() > math.exp(-away / 16):
            continue
        radius = rng.uniform(0.7, 2.1)
        drops = np.maximum(drops, np.clip(radius + 0.6 - np.hypot(xx - x, yy - y), 0, 1)
                           * rng.uniform(0.45, 0.85))
        placed += 1
    return bright, alpha, np.maximum(cloud, drops) * (1 - figure)


def total_alpha(alpha, outside):
    """Nothing may touch the border: the texture is clamped and the mesh ends there."""
    yy, xx = np.mgrid[0:SIZE, 0:SIZE].astype(np.float32)
    edge = np.minimum(np.minimum(xx, SIZE - 1 - xx), np.minimum(yy, SIZE - 1 - yy))
    return np.clip(alpha + outside, 0, 1) * smooth(2, 12, edge)


def icon_mask():
    """What the client lays over a WoW icon so that it looks sprayed too (Sprays.cpp, ComposeIcon).

    A = how much paint, overspray included; R = brightness, 0.5 leaves the icon as it is;
    G = how much of the dark rim. The icon itself fills the middle ICON_HALF of the picture.
    """
    rng = np.random.default_rng(4600)
    yy, xx = np.mgrid[0:SIZE, 0:SIZE].astype(np.float32)
    x, y = np.abs(xx - (SIZE - 1) / 2), np.abs(yy - (SIZE - 1) / 2)
    corner = 16.0                               # a square with round corners, as a distance to its edge
    half = SIZE / 2 * ICON_HALF - corner
    out = np.hypot(np.maximum(x - half, 0), np.maximum(y - half, 0)) + np.minimum(np.maximum(x - half, y - half), 0)
    inside = corner - out + (noise(rng, 12) - 0.5) * 5
    figure = smooth(-0.8, 0.8, inside)
    rim = 1 - smooth(3.5, 6.5, inside)
    bright, alpha, outside = coat(rng, figure)
    return np.dstack([np.clip(bright / 2, 0, 1), rim * figure, np.zeros_like(rim),
                      total_alpha(alpha, outside)])


def paint(index, emblem):
    """An RGBA float picture, colours bled out under the transparent parts."""
    drawn = emblem()
    layers, spray_colour = drawn[0], drawn[1]
    cut = shrink(drawn[2].mask()) if len(drawn) > 2 else None
    rng = np.random.default_rng(4500 + index)

    covered = np.zeros((SIZE, SIZE), np.float32)
    colour = np.zeros((SIZE, SIZE, 3), np.float32)
    for tint, stencil in layers:
        mask = shrink(stencil.mask())
        if cut is not None:
            mask = mask * (1 - cut)
        colour = colour * (1 - mask[..., None]) + np.array(tint, np.float32) * mask[..., None]
        covered = np.maximum(covered, mask)

    # the dark rim around the whole figure
    distance = ndimage.distance_transform_edt(covered < 0.5)
    rim = 1 - smooth(4.2, 6.2, distance)
    figure = np.maximum(covered, rim)
    colour = colour * covered[..., None] + np.array(INK, np.float32) * (1 - covered[..., None])

    bright, alpha, outside = coat(rng, figure)
    colour = colour * bright[..., None]
    total = total_alpha(alpha, outside)
    mix = (outside / np.maximum(alpha + outside, 1e-4))[..., None]
    colour = colour * (1 - mix) + np.array(spray_colour, np.float32) * mix

    # bleed: a transparent texel takes the colour of the nearest painted one, else the mipmaps
    # and the filtering pull in black
    nearest = ndimage.distance_transform_edt(total < 0.02, return_distances=False,
                                             return_indices=True)
    colour = colour[nearest[0], nearest[1]]
    return np.dstack([np.clip(colour, 0, 1), total])


# ---------------------------------------------------------------- BLP2, DXT5, mipmaps

def dxt5(rgba):
    """The block data of one level, through Pillow's DDS writer."""
    buffer = io.BytesIO()
    Image.fromarray(rgba, 'RGBA').save(buffer, 'DDS', pixel_format='DXT5')
    return buffer.getvalue()[128:]


def write_blp(picture, path):
    """picture: RGBA floats, square, a power of two."""
    levels = []
    level = picture
    while True:
        size = level.shape[0]
        padded = level
        if size < 4:    # a block is 4 x 4
            padded = np.tile(level, (4 // size, 4 // size, 1))
        levels.append(dxt5((padded * 255 + 0.5).astype(np.uint8)))
        if size == 1:
            break
        # shrink with the colours weighted by coverage, so no fringe creeps in
        boxes = level.reshape(size // 2, 2, size // 2, 2, 4)
        alpha = boxes[..., 3:4]
        total = alpha.sum((1, 3))
        weighted = (boxes[..., :3] * alpha).sum((1, 3)) / np.maximum(total, 1e-4)
        plain = boxes[..., :3].mean((1, 3))
        level = np.concatenate([np.where(total > 0.02, weighted, plain), total / 4], -1)

    size = picture.shape[0]
    offsets, sizes, at = [0] * 16, [0] * 16, 148 + 1024
    for i, data in enumerate(levels):
        offsets[i], sizes[i] = at, len(data)
        at += len(data)
    with open(path, 'wb') as out:
        out.write(struct.pack('<4sIBBBBII', b'BLP2', 1, 2, 8, 7, 1, size, size))
        out.write(struct.pack('<16I', *offsets) + struct.pack('<16I', *sizes) + bytes(1024))
        for data in levels:
            out.write(data)


def write_hiss(path):
    """The can: a short breath of filtered noise that starts at once and dies away, 22 kHz mono."""
    rate, seconds = 22050, 0.62
    count = int(rate * seconds)
    rng = np.random.default_rng(4700)
    white = rng.standard_normal(count)
    spectrum = np.fft.rfft(white)
    hz = np.fft.rfftfreq(count, 1 / rate)
    # the air of a nozzle: little under 2 kHz, a broad top, a slight whistle
    shape = smooth(900, 4200, hz) * (1 - 0.55 * smooth(7000, 11000, hz))
    shape += 0.5 * np.exp(-((hz - 5200) / 500.0) ** 2)
    air = np.fft.irfft(spectrum * shape, count)
    t = np.arange(count) / rate
    swell = smooth(0, 0.012, t) * (1 - smooth(0.30, seconds, t)) * (1 + 0.18 * np.sin(t * 2 * math.pi * 11))
    air = air * swell / np.abs(air * swell).max()
    with wave.open(path, 'wb') as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(rate)
        out.writeframes((air * 0.32 * 32767).astype('<i2').tobytes())


def sheet(pictures, path):
    """All emblems over three grounds, two sizes: how they read on a wall and from far away."""
    rng = np.random.default_rng(1)
    grounds = [(0.42, 0.40, 0.37), (0.27, 0.33, 0.15), (0.36, 0.25, 0.15)]
    columns = 6
    rows = (len(pictures) + columns - 1) // columns
    canvas = np.zeros((rows * (SIZE + 72), columns * SIZE, 3), np.float32)
    for i, picture in enumerate(pictures):
        ground = np.array(grounds[(i + i // columns) % 3], np.float32)
        y, x = (i // columns) * (SIZE + 72), (i % columns) * SIZE
        cell = ground * (0.75 + 0.5 * np.repeat(noise(rng, 20)[..., None], 3, 2))
        alpha = picture[..., 3:4]
        canvas[y:y + SIZE, x:x + SIZE] = cell * (1 - alpha) + picture[..., :3] * alpha
        small = picture.reshape(SIZE // 4, 4, SIZE // 4, 4, 4).mean((1, 3))
        strip = np.tile(ground, (72, SIZE, 1))
        strip[4:68, 96:160] = strip[4:68, 96:160] * (1 - small[..., 3:4]) + small[..., :3] * small[..., 3:4]
        canvas[y + SIZE:y + SIZE + 72, x:x + SIZE] = strip
    Image.fromarray((np.clip(canvas, 0, 1) * 255).astype(np.uint8)).save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('out')
    parser.add_argument('--sheet')
    options = parser.parse_args()
    os.makedirs(options.out, exist_ok=True)
    pictures = []
    for i, emblem in enumerate(EMBLEMS, 1):
        pictures.append(paint(i, emblem))
        path = os.path.join(options.out, 'Emblem%02d.blp' % i)
        write_blp(pictures[-1], path)
        print('%s  %-13s %d bytes' % (path, emblem.__name__, os.path.getsize(path)))
    mask = icon_mask()
    path = os.path.join(options.out, 'Mask.blp')
    write_blp(mask, path)
    print('%s  %-13s %d bytes' % (path, 'icon mask', os.path.getsize(path)))
    path = os.path.join(options.out, 'Spray.wav')
    write_hiss(path)
    print('%s  %-13s %d bytes' % (path, 'the can', os.path.getsize(path)))
    if options.sheet:
        sheet(pictures, options.sheet)


if __name__ == '__main__':
    main()
