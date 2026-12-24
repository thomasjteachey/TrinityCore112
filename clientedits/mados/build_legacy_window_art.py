#!/usr/bin/env python3
"""Draw the art of the Legacy window for Mados.

Every pixel is made here, from shapes, gradients and noise: nothing is read from another
game's files. Output:

  <out>/Legacy.tga           all the small pieces on one sheet, twice their size on screen
  <out>/BgTrack.tga          the three page backgrounds
  <out>/BgChallenges.tga
  <out>/BgTrees.tga
  <out>/Micro{Up,Down,Disabled}.tga   the micro menu button
  <lua>  CenturionLegacyArt = { name = { file, l, r, t, b, sheet w, sheet h, uiW, uiH } }

usage: build_legacy_window_art.py <out dir> <lua file>

<out dir> is normally D:\\mados-forever\\art\\legacy\\Interface\\Centurion\\Legacy, <lua file>
...\\Realm\\Modules\\CenturionLegacyArt.lua in the Mados tree.
"""
import math
import os
import random
import struct
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

PX = 2                    # sheet pixels per screen unit
SS = 3                    # drawn this many times larger, then shrunk
SHEET = (1024, 1024)
GAP = 4

BRONZE_LIGHT, BRONZE, BRONZE_DARK = (240, 208, 142), (166, 124, 66), (62, 42, 22)
STEEL_LIGHT, STEEL, STEEL_DARK = (172, 176, 184), (98, 102, 110), (36, 38, 44)
GREEN_LIGHT, GREEN, GREEN_DARK = (190, 246, 150), (84, 168, 62), (20, 58, 20)


def write_tga(image, path):
    """Uncompressed 32-bit TGA, bottom row first: what the 3.3.5 texture loader takes."""
    image = image.convert('RGBA')
    red, green, blue, alpha = image.split()
    body = Image.merge('RGBA', (blue, green, red, alpha)).transpose(Image.FLIP_TOP_BOTTOM).tobytes()
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, image.width, image.height, 32, 8)
    with open(path, 'wb') as handle:
        handle.write(header + body)


# ------------------------------------------------------------------ shapes

class Piece:
    """A canvas in screen units; masks are 8-bit images of its full drawing size."""

    def __init__(self, width, height):
        self.k = PX * SS
        self.size = (int(round(width * self.k)), int(round(height * self.k)))
        self.width, self.height = width, height
        self.image = Image.new('RGBA', self.size, (0, 0, 0, 0))

    def mask(self, draw):
        mask = Image.new('L', self.size, 0)
        draw(ImageDraw.Draw(mask), self.k)
        return mask

    def rounded(self, inset, radius, box=None):
        left, top, right, bottom = box or (0, 0, self.width, self.height)
        return self.mask(lambda d, k: d.rounded_rectangle(
            ((left + inset) * k, (top + inset) * k, (right - inset) * k - 1, (bottom - inset) * k - 1),
            radius=max(0, radius) * k, fill=255))

    def polygon(self, points):
        return self.mask(lambda d, k: d.polygon([(x * k, y * k) for x, y in points], fill=255))

    def ellipse(self, cx, cy, rx, ry=None):
        ry = rx if ry is None else ry
        return self.mask(lambda d, k: d.ellipse(((cx - rx) * k, (cy - ry) * k, (cx + rx) * k, (cy + ry) * k), fill=255))

    def line(self, points, width):
        def draw(d, k):
            pts = [(x * k, y * k) for x, y in points]
            d.line(pts, fill=255, width=int(width * k), joint='curve')
            r = width * k / 2
            for x, y in (pts[0], pts[-1]):
                d.ellipse((x - r, y - r, x + r, y + r), fill=255)
        return self.mask(draw)

    def fill(self, mask, colour, alpha=1.0):
        """One colour, or a list of colours as a top to bottom gradient."""
        if isinstance(colour, list):
            layer = gradient(self.size, colour, mask.getbbox())
        else:
            layer = Image.new('RGBA', self.size, tuple(colour) + (255,))
        if alpha < 1:
            mask = mask.point(lambda v: int(v * alpha))
        layer.putalpha(mask)
        self.image = Image.alpha_composite(self.image, layer)

    def soften(self, mask, radius):
        return mask.filter(ImageFilter.GaussianBlur(radius * self.k))

    def grain(self, mask, amount, seed):
        rng = np.random.default_rng(seed)
        noise = rng.normal(0, 1, (self.size[1] // 4 + 1, self.size[0] // 4 + 1))
        noise = Image.fromarray(np.clip(128 + noise * 60, 0, 255).astype('uint8')).resize(self.size, Image.BICUBIC)
        noise = noise.filter(ImageFilter.GaussianBlur(self.k * 0.25))
        dark = noise.point(lambda v: max(0, 128 - v) * amount // 100)
        self.fill(ImageChops.multiply(dark.point(lambda v: min(255, v)), mask), (0, 0, 0))

    def done(self):
        return self.image.resize((int(round(self.width * PX)), int(round(self.height * PX))), Image.LANCZOS)


def gradient(size, colours, box=None):
    width, height = size
    top, bottom = (box[1], box[3]) if box else (0, height)
    y = np.clip((np.arange(height) - top) / max(1, bottom - top - 1), 0, 1) * (len(colours) - 1)
    low = np.minimum(y.astype(int), len(colours) - 2)
    part = (y - low)[:, None]
    table = np.array(colours, dtype=float)
    rows = table[low] * (1 - part) + table[low + 1] * part
    data = np.zeros((height, width, 4), 'uint8')
    data[:, :, :3] = rows[:, None, :]
    data[:, :, 3] = 255
    return Image.fromarray(data, 'RGBA')


def subtract(a, b):
    return ImageChops.subtract(a, b)


def metal_ring(piece, outer, inner, light, mid, dark):
    """A bevelled band between two masks: dark edge, body, lit upper lip."""
    band = subtract(outer, inner)
    piece.fill(band, dark)
    core = ImageChops.multiply(band, band.filter(ImageFilter.GaussianBlur(piece.k * 0.5)).point(lambda v: 255 if v > 200 else 0))
    piece.fill(core, [light, mid, mid, dark])
    shifted = ImageChops.offset(core, 0, int(piece.k * 0.5))
    piece.fill(subtract(core, shifted), light, 0.8)


# ------------------------------------------------------------------ pieces

def window_frame():
    """The window's border as a nine-slice tile; its middle stays clear."""
    p = Piece(96, 96)
    outer, inner = p.rounded(2, 7), p.rounded(9, 3)
    p.fill(p.soften(p.rounded(1, 8), 1.2), (0, 0, 0), 0.7)
    p.image = Image.composite(Image.new('RGBA', p.size, (0, 0, 0, 0)), p.image, inner)
    metal_ring(p, outer, inner, (206, 172, 112), (116, 84, 44), (38, 26, 14))
    groove = subtract(p.rounded(5, 5), p.rounded(5.8, 4.4))
    p.fill(groove, (30, 20, 10), 0.8)
    for x, y in ((8.5, 8.5), (87.5, 8.5), (8.5, 87.5), (87.5, 87.5)):
        stud = p.polygon([(x, y - 7), (x + 7, y), (x, y + 7), (x - 7, y)])
        p.fill(p.soften(stud, 0.8), (0, 0, 0), 0.8)
        p.fill(stud, [BRONZE_LIGHT, BRONZE, BRONZE_DARK])
        p.fill(p.polygon([(x, y - 3.4), (x + 3.4, y), (x, y + 3.4), (x - 3.4, y)]), [(120, 190, 214), (26, 66, 92)])
    return p.done()


def shield_points(cx, top, width, height, inset=0.0):
    """A heater shield with a shallow notched head."""
    w, h = width / 2 - inset, height - 2 * inset
    top += inset
    points = [(cx - w, top + h * 0.06), (cx - w * 0.5, top + h * 0.075), (cx, top), (cx + w * 0.5, top + h * 0.075),
              (cx + w, top + h * 0.06)]
    for i in range(17):
        t = i / 16 * math.pi / 2
        points.append((cx + w * math.cos(t) ** 0.8, top + h * 0.45 + h * 0.55 * math.sin(t)))
    for i in range(17):
        t = math.pi / 2 - i / 16 * math.pi / 2
        points.append((cx - w * math.cos(t) ** 0.8, top + h * 0.45 + h * 0.55 * math.sin(t)))
    return points


def star_points(cx, cy, outer, inner, count=5):
    points = []
    for i in range(count * 2):
        r = outer if i % 2 == 0 else inner
        a = -math.pi / 2 + i * math.pi / count
        points.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return points


def shield():
    p = Piece(92, 128)
    outer = p.polygon(shield_points(46, 6, 84, 116))
    inner = p.polygon(shield_points(46, 6, 84, 116, 7))
    p.fill(p.soften(outer, 2.4), (0, 0, 0), 0.85)
    metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
    p.fill(inner, [(52, 110, 142), (24, 62, 92), (8, 24, 40)])
    half = ImageChops.multiply(inner, p.mask(lambda d, k: d.rectangle((46 * k, 0, 92 * k, 128 * k), fill=255)))
    p.fill(half, (0, 0, 0), 0.22)
    star = p.polygon(star_points(46, 38, 15, 6.4))
    p.fill(p.soften(star, 1.4), (0, 0, 0), 0.7)
    p.fill(star, [(255, 236, 170), (222, 164, 66)])
    plate = p.rounded(0, 5, (17, 58, 75, 94))
    p.fill(ImageChops.multiply(plate, inner), (4, 12, 22), 0.55)
    return p.done()


def side_tab(selected):
    p = Piece(48, 52)
    outer = p.rounded(0, 7, (-10, 1, 46, 51))
    inner = p.rounded(0, 5, (-10, 4, 43, 48))
    p.fill(p.soften(outer, 1), (0, 0, 0), 0.7)
    if selected:
        metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
        p.fill(inner, [(70, 56, 34), (36, 27, 15)])
    else:
        metal_ring(p, outer, inner, (150, 124, 82), (88, 66, 38), (30, 21, 12))
        p.fill(inner, [(34, 28, 20), (16, 13, 9)])
    return p.done()


def panel(light, mid, dark, face, seed):
    """A card as a nine-slice tile."""
    p = Piece(64, 64)
    outer, inner = p.rounded(2, 6), p.rounded(5, 4)
    p.fill(p.soften(outer, 1), (0, 0, 0), 0.6)
    metal_ring(p, outer, inner, light, mid, dark)
    p.fill(inner, face)
    line = subtract(p.rounded(7, 3), p.rounded(7.7, 2.6))
    p.fill(line, light, 0.25)
    return p.done()


def diamond(on):
    p = Piece(48, 48)
    outer = p.polygon([(24, 2), (46, 24), (24, 46), (2, 24)])
    inner = p.polygon([(24, 8), (40, 24), (24, 40), (8, 24)])
    p.fill(p.soften(outer, 1.2), (0, 0, 0), 0.8)
    if on:
        metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
        p.fill(inner, [(48, 104, 136), (10, 34, 54)])
    else:
        metal_ring(p, outer, inner, STEEL_LIGHT, STEEL, STEEL_DARK)
        p.fill(inner, [(56, 58, 62), (26, 27, 30)])
    return p.done()


def icon_frame(light, mid, dark):
    """Goes round a 50 unit icon; the hole is 48."""
    p = Piece(64, 64)
    outer, inner = p.rounded(3, 7), p.rounded(8, 3)
    p.fill(subtract(p.soften(outer, 1.2), inner), (0, 0, 0), 0.8)
    metal_ring(p, outer, inner, light, mid, dark)
    p.fill(subtract(inner, p.rounded(9, 2.5)), (0, 0, 0), 0.7)
    return p.done()


def check():
    p = Piece(28, 28)
    tick = p.line([(6, 15), (12, 21), (22, 7)], 4)
    p.fill(p.soften(p.line([(6, 15), (12, 21), (22, 7)], 6), 0.6), (0, 0, 0), 0.9)
    p.fill(tick, [(214, 255, 170), (70, 176, 48)])
    return p.done()


def bar_frame():
    p = Piece(48, 24)
    outer, inner = p.rounded(2, 6), p.rounded(6, 2.5)
    p.fill(subtract(p.soften(outer, 1), inner), (0, 0, 0), 0.7)
    metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
    return p.done()


def bar_fill():
    p = Piece(16, 12)
    whole = p.mask(lambda d, k: d.rectangle((0, 0, 16 * k, 12 * k), fill=255))
    p.fill(whole, [(142, 222, 240), (52, 146, 184), (24, 88, 124), (40, 116, 152)])
    return p.done()


def ribbon(light, mid, dark):
    """The band behind a challenge's name: a left cap, a stretch, a swallow tail."""
    p = Piece(96, 40)
    body = p.polygon([(3, 4), (93, 4), (80, 19), (93, 34), (3, 34)])
    p.fill(ImageChops.offset(p.soften(body, 1.2), 0, int(1.5 * p.k)), (0, 0, 0), 0.7)
    p.fill(body, [light, mid, dark])
    for y in (7, 31):
        stitch = ImageChops.multiply(body, p.mask(lambda d, k: d.rectangle((0, y * k, 96 * k, (y + 0.8) * k), fill=255)))
        p.fill(stitch, (255, 226, 160), 0.45)
    return p.done()


def selected_edge():
    p = Piece(64, 64)
    ring = subtract(p.rounded(2, 7), p.rounded(5, 5))
    p.fill(p.soften(ring, 2.2), (255, 206, 96), 0.9)
    p.fill(ring, (255, 224, 140), 0.85)
    return p.done()


def slot():
    p = Piece(48, 24)
    outer, inner = p.rounded(1, 4), p.rounded(2, 3)
    p.fill(outer, (112, 88, 54), 0.8)
    p.fill(inner, [(14, 12, 10), (34, 28, 21)], 0.95)
    return p.done()


def list_row(kind):
    p = Piece(64, 26)
    outer, inner = p.rounded(1, 5), p.rounded(2.5, 3.5)
    if kind == 'header':
        metal_ring(p, outer, inner, (190, 156, 100), (110, 80, 44), (38, 26, 14))
        p.fill(inner, [(84, 60, 32), (44, 30, 16)])
    elif kind == 'selected':
        metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
        p.fill(inner, [(40, 96, 124), (14, 44, 66)])
    else:
        p.fill(outer, (0, 0, 0), 0.45)
        p.fill(inner, [(48, 40, 30), (28, 23, 17)], 0.85)
    return p.done()


def ring():
    p = Piece(130, 130)
    outer, inner = p.ellipse(65, 65, 61), p.ellipse(65, 65, 52)
    p.fill(subtract(p.soften(outer, 2), inner), (0, 0, 0), 0.85)
    metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
    p.fill(subtract(p.ellipse(65, 65, 57), p.ellipse(65, 65, 56)), (40, 26, 12), 0.8)
    for i in range(4):
        a = math.pi / 4 + i * math.pi / 2
        x, y = 65 + 56.5 * math.cos(a), 65 + 56.5 * math.sin(a)
        p.fill(p.ellipse(x, y, 5.4), BRONZE_DARK)
        p.fill(p.ellipse(x, y, 4.4), [BRONZE_LIGHT, BRONZE])
    return p.done()


def tree_card():
    p = Piece(142, 93)
    shape = [(0, 14), (98, 14), (126, 46.5), (98, 79), (0, 79)]
    inside = [(0, 17), (96.5, 17), (122, 46.5), (96.5, 76), (0, 76)]
    outer, inner = p.polygon(shape), p.polygon(inside)
    p.fill(p.soften(outer, 1.6), (0, 0, 0), 0.7)
    metal_ring(p, outer, inner, (190, 156, 100), (110, 80, 44), (38, 26, 14))
    p.fill(inner, [(50, 42, 30), (24, 20, 14)])
    return p.done()


def tree_card_glow():
    p = Piece(142, 93)
    edge = subtract(p.polygon([(0, 13), (98.6, 13), (127.5, 46.5), (98.6, 80), (0, 80)]),
                    p.polygon([(0, 18), (96, 18), (121, 46.5), (96, 75), (0, 75)]))
    p.fill(p.soften(edge, 3.2), (255, 198, 80), 1.0)
    p.fill(edge, (255, 226, 146), 0.9)
    return p.done()


def rank_box():
    p = Piece(40, 20)
    outer, inner = p.rounded(1, 5), p.rounded(2.4, 4)
    p.fill(p.soften(outer, 0.7), (0, 0, 0), 0.8)
    p.fill(outer, [BRONZE, BRONZE_DARK])
    p.fill(inner, [(10, 10, 12), (30, 28, 26)])
    return p.done()


def points_bar():
    p = Piece(64, 37)
    outer, inner = p.rounded(2, 8), p.rounded(4.5, 6)
    p.fill(p.soften(outer, 1), (0, 0, 0), 0.7)
    metal_ring(p, outer, inner, (190, 156, 100), (110, 80, 44), (38, 26, 14))
    p.fill(inner, [(18, 34, 46), (8, 16, 24)])
    return p.done()


def spent_circle():
    p = Piece(36, 36)
    outer, inner = p.ellipse(18, 18, 16), p.ellipse(18, 18, 12.6)
    p.fill(p.soften(outer, 1), (0, 0, 0), 0.8)
    metal_ring(p, outer, inner, BRONZE_LIGHT, BRONZE, BRONZE_DARK)
    p.fill(inner, [(44, 100, 132), (10, 34, 54)])
    return p.done()


def arc_arrow(p, cx, cy, radius, start, sweep, width, head):
    steps = 40
    points = [(cx + radius * math.cos(math.radians(start + sweep * i / steps)),
               cy + radius * math.sin(math.radians(start + sweep * i / steps))) for i in range(steps + 1)]
    body = p.line(points, width)
    end = math.radians(start + sweep)
    x, y = points[-1]
    direction = end + (math.pi / 2 if sweep > 0 else -math.pi / 2)
    tip = (x + head * math.cos(direction), y + head * math.sin(direction))
    side = (head * 0.95 * math.cos(end), head * 0.95 * math.sin(end))
    return ImageChops.lighter(body, p.polygon([tip, (x + side[0], y + side[1]), (x - side[0], y - side[1])]))


def reset_icon():
    p = Piece(28, 28)
    shape = arc_arrow(p, 14, 14.5, 7.6, -40, -285, 3, 6)
    p.fill(p.soften(shape, 1), (0, 0, 0), 0.9)
    p.fill(shape, [(255, 214, 120), (190, 122, 40)])
    return p.done()


def undo_icon():
    p = Piece(28, 28)
    shape = ImageChops.lighter(p.line([(9, 10), (17, 10), (21, 13), (22, 17), (20, 21), (15, 22.5), (10, 22.5)], 3),
                               p.polygon([(3, 10), (11, 3.5), (11, 16.5)]))
    p.fill(p.soften(shape, 1), (0, 0, 0), 0.9)
    p.fill(shape, [(255, 214, 120), (190, 122, 40)])
    return p.done()


def plus_minus(plus):
    p = Piece(22, 22)
    outer, inner = p.rounded(1, 4.5), p.rounded(2.6, 3.2)
    p.fill(outer, [BRONZE_LIGHT, BRONZE_DARK])
    p.fill(inner, [(150, 34, 24), (76, 12, 8)])
    sign = p.rounded(0, 0.5, (6, 9.6, 16, 12.4))
    if plus:
        sign = ImageChops.lighter(sign, p.rounded(0, 0.5, (9.6, 6, 12.4, 16)))
    p.fill(sign, (255, 218, 130))
    return p.done()


def edge_line():
    p = Piece(16, 12)
    p.fill(p.mask(lambda d, k: d.rectangle((0, 3 * k, 16 * k, 9 * k), fill=255)), (0, 0, 0), 0.8)
    p.fill(p.mask(lambda d, k: d.rectangle((0, 4.2 * k, 16 * k, 7.8 * k), fill=255)), [(255, 255, 255), (170, 170, 170)])
    return p.done()


def edge_head():
    p = Piece(18, 22)
    p.fill(p.polygon([(0, 0), (18, 11), (0, 22)]), (0, 0, 0), 0.8)
    p.fill(p.polygon([(1.4, 2.6), (15.2, 11), (1.4, 19.4)]), [(255, 255, 255), (170, 170, 170)])
    return p.done()


def magnifier():
    p = Piece(16, 16)
    p.fill(subtract(p.ellipse(6.6, 6.6, 5), p.ellipse(6.6, 6.6, 3.4)), (200, 190, 170))
    p.fill(p.line([(10.6, 10.6), (14, 14)], 2.2), (200, 190, 170))
    return p.done()


def notice():
    p = Piece(16, 16)
    p.fill(p.soften(p.ellipse(8, 8, 6), 0.8), (0, 0, 0), 0.8)
    p.fill(p.ellipse(8, 8, 5.6), [(255, 224, 130), (206, 116, 22)])
    p.fill(p.rounded(0, 0.8, (7, 4, 9, 9)), (66, 24, 4))
    p.fill(p.ellipse(8, 11, 1.1), (66, 24, 4))
    return p.done()


def glow():
    p = Piece(64, 64)
    p.fill(p.soften(subtract(p.rounded(8, 8), p.rounded(13, 5)), 3), (255, 255, 255), 1.0)
    return p.done()


PIECES = [
    ('Frame', window_frame), ('Shield', shield), ('Ring', ring), ('TreeCard', tree_card), ('TreeCardGlow', tree_card_glow),
    ('CardOn', lambda: panel(BRONZE_LIGHT, BRONZE, BRONZE_DARK, [(74, 58, 38), (42, 32, 21)], 1)),
    ('CardNow', lambda: panel(GREEN_LIGHT, GREEN, GREEN_DARK, [(44, 74, 40), (20, 38, 20)], 2)),
    ('CardOff', lambda: panel(STEEL_LIGHT, STEEL, STEEL_DARK, [(44, 44, 46), (25, 25, 27)], 3)),
    ('Selected', selected_edge), ('Glow', glow),
    ('IconGold', lambda: icon_frame(BRONZE_LIGHT, BRONZE, BRONZE_DARK)),
    ('IconGreen', lambda: icon_frame(GREEN_LIGHT, GREEN, GREEN_DARK)),
    ('IconGrey', lambda: icon_frame(STEEL_LIGHT, STEEL, STEEL_DARK)),
    ('RibbonNormal', lambda: ribbon((150, 100, 52), (108, 68, 32), (70, 42, 18))),
    ('RibbonHardcore', lambda: ribbon((168, 52, 40), (118, 28, 22), (72, 14, 12))),
    ('RibbonOff', lambda: ribbon((92, 90, 88), (66, 64, 62), (42, 41, 40))),
    ('Diamond', lambda: diamond(True)), ('DiamondOff', lambda: diamond(False)),
    ('Tab', lambda: side_tab(False)), ('TabSelected', lambda: side_tab(True)),
    ('PointsBar', points_bar), ('SpentCircle', spent_circle), ('Check', check), ('RankBox', rank_box),
    ('BarFrame', bar_frame), ('Slot', slot), ('BarFill', bar_fill),
    ('RowHeader', lambda: list_row('header')), ('Row', lambda: list_row('row')), ('RowSelected', lambda: list_row('selected')),
    ('Reset', reset_icon), ('Undo', undo_icon), ('Plus', lambda: plus_minus(True)), ('Minus', lambda: plus_minus(False)),
    ('EdgeLine', edge_line), ('EdgeHead', edge_head), ('Search', magnifier), ('Notice', notice),
]


# ------------------------------------------------------------------ page backgrounds

BG = (1024, 512)


def cloud(seed, octaves=6, persistence=0.55):
    """Smooth noise in 0..1."""
    rng = np.random.default_rng(seed)
    total = np.zeros((BG[1], BG[0]))
    weight, sum_ = 1.0, 0.0
    for octave in range(octaves):
        cells = 4 * 2 ** octave
        grid = Image.fromarray((rng.random((cells // 2 + 1, cells + 1)) * 255).astype('uint8'))
        total += np.asarray(grid.resize(BG, Image.BICUBIC), dtype=float) / 255 * weight
        sum_ += weight
        weight *= persistence
    return total / sum_


def shade(base, light, value):
    return np.array(base)[None, None, :] * (1 - value[:, :, None]) + np.array(light)[None, None, :] * value[:, :, None]


def vignette(strength=0.65):
    y, x = np.mgrid[0:BG[1], 0:BG[0]]
    d = np.sqrt(((x / BG[0] - 0.5) * 1.9) ** 2 + ((y / BG[1] - 0.5) * 1.9) ** 2)
    return np.clip(1 - strength * np.clip(d - 0.35, 0, 1) ** 1.3, 0, 1)


def finish(data):
    return Image.fromarray(np.clip(data, 0, 255).astype('uint8'), 'RGB').convert('RGBA')


def ridge(seed, height, rough):
    rng = np.random.default_rng(seed)
    points = [height, height]
    amount = rough
    while len(points) < 1025:
        new = []
        for a, b in zip(points, points[1:]):
            new += [a, (a + b) / 2 + rng.uniform(-amount, amount)]
        points = new + [points[-1]]
        amount *= 0.52
    return np.array(points[:BG[0]])


def bg_track():
    """Dusk over a range of hills, brightest behind the shield."""
    y, x = np.mgrid[0:BG[1], 0:BG[0]]
    sky = shade((12, 20, 36), (58, 78, 104), np.clip(y / BG[1] * 1.1, 0, 1))
    sun = np.exp(-(((x - 512) / 330.0) ** 2 + ((y - 118) / 130.0) ** 2))
    sky += sun[:, :, None] * np.array((128, 92, 44))
    sky *= (0.82 + 0.36 * cloud(11))[:, :, None]
    rng = np.random.default_rng(5)
    for _ in range(150):
        sx, sy = rng.integers(0, BG[0]), int(rng.random() ** 1.6 * 230)
        sky[sy, sx] += rng.uniform(40, 130)
    for index, (height, rough, colour) in enumerate(((270, 80, (38, 52, 72)), (335, 64, (26, 37, 52)), (410, 46, (15, 22, 32)))):
        line = ridge(20 + index, height, rough)
        depth = np.clip(y - line[None, :], 0, 60) / 60
        inside = y >= line[None, :]
        tone = np.array(colour)[None, None, :] * (1.25 - 0.45 * depth[:, :, None]) * (0.9 + 0.2 * cloud(30 + index))[:, :, None]
        sky = np.where(inside[:, :, None], tone, sky)
    return finish(sky * vignette(0.6)[:, :, None])


def bg_challenges():
    """Dark leather with a pressed lattice."""
    y, x = np.mgrid[0:BG[1], 0:BG[0]]
    data = shade((26, 20, 15), (56, 43, 30), cloud(41, 7, 0.68))
    a, b = (x * 0.9 + y) % 64, (x * 0.9 - y) % 64
    crease = np.minimum(np.minimum(a, 64 - a), np.minimum(b, 64 - b))
    data *= (1 - 0.34 * np.exp(-(crease / 1.6) ** 2))[:, :, None]
    data += (np.exp(-((crease - 3.4) / 1.4) ** 2) * 9)[:, :, None]
    return finish(data * vignette(0.6)[:, :, None])


def bg_trees():
    """A great tree in low relief on slate."""
    data = shade((17, 25, 28), (42, 56, 58), cloud(61, 7, 0.62))
    big = Image.new('L', (BG[0] * 2, BG[1] * 2), 0)
    draw = ImageDraw.Draw(big)
    rng = random.Random(9)

    def branch(px, py, angle, length, width, depth):
        steps = 5
        for _ in range(steps):
            angle += rng.uniform(-0.12, 0.12)
            nx, ny = px + math.cos(angle) * length / steps, py + math.sin(angle) * length / steps
            draw.line((px, py, nx, ny), fill=255, width=max(1, int(width)))
            draw.ellipse((nx - width / 2, ny - width / 2, nx + width / 2, ny + width / 2), fill=255)
            px, py, width = nx, ny, width * 0.93
        if depth == 0:
            for _ in range(5):
                lx, ly, r = px + rng.uniform(-22, 22), py + rng.uniform(-22, 22), rng.uniform(4, 11)
                draw.ellipse((lx - r, ly - r * 0.7, lx + r, ly + r * 0.7), fill=170)
            return
        for turn in (-rng.uniform(0.32, 0.62), rng.uniform(0.32, 0.62)):
            branch(px, py, angle + turn, length * rng.uniform(0.72, 0.84), width * 0.7, depth - 1)
        if rng.random() < 0.5:
            branch(px, py, angle + rng.uniform(-0.15, 0.15), length * 0.7, width * 0.55, depth - 1)

    cx = 1180
    branch(cx, 1024, -math.pi / 2, 250, 62, 7)
    for turn in (-1.15, -0.7, 0.75, 1.2):                 # roots
        draw.line((cx, 960, cx + math.sin(turn) * 260, 1024 + math.cos(turn) * 40), fill=255, width=26)
    relief = np.asarray(big.resize(BG, Image.LANCZOS).filter(ImageFilter.GaussianBlur(0.8)), dtype=float) / 255
    soft = np.asarray(big.resize(BG, Image.LANCZOS).filter(ImageFilter.GaussianBlur(9)), dtype=float) / 255
    light = np.roll(relief, (-2, -2), (0, 1)) - np.roll(relief, (2, 2), (0, 1))
    data += (soft * 16 + relief * 12)[:, :, None] * np.array((0.75, 1.0, 0.85)) + (light * 13)[:, :, None]
    return finish(data * vignette(0.6)[:, :, None])


# ------------------------------------------------------------------ the micro button

def micro(kind):
    """32 x 64 like the stock micro buttons: the button sits in the lower 41 rows."""
    k = 8
    image = Image.new('RGBA', (32 * k, 64 * k), (0, 0, 0, 0))

    def box(inset, radius):
        mask = Image.new('L', image.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle(((1 + inset) * k, (24 + inset) * k, (31 - inset) * k - 1, (63 - inset) * k - 1),
                                               radius=radius * k, fill=255)
        return mask

    def put(mask, colours):
        nonlocal image
        layer = gradient(image.size, colours, mask.getbbox())
        layer.putalpha(mask)
        image = Image.alpha_composite(image, layer)

    put(box(0, 3), [(20, 16, 12), (10, 8, 6)])
    put(box(1, 2.5), [(158, 144, 120), (70, 60, 46)] if kind != 'Down' else [(70, 60, 46), (120, 108, 88)])
    put(box(2.4, 1.6), [(58, 50, 40), (26, 22, 18)] if kind != 'Down' else [(20, 17, 14), (40, 34, 27)])
    crest = shield().resize((int(20.5 * k), int(28.5 * k)), Image.LANCZOS)
    shift = 1 if kind == 'Down' else 0
    image.alpha_composite(crest, (int((5.7 + shift) * k), int((29.2 + shift) * k)))
    image = image.resize((32, 64), Image.LANCZOS)
    if kind == 'Disabled':
        grey = image.convert('LA').convert('RGBA')
        grey.putalpha(image.getchannel('A'))
        image = Image.blend(grey, Image.new('RGBA', image.size, (0, 0, 0, 0)), 0.0)
        red, green, blue, alpha = image.split()
        image = Image.merge('RGBA', [c.point(lambda v: int(v * 0.62)) for c in (red, green, blue)] + [alpha])
    elif kind == 'Down':
        red, green, blue, alpha = image.split()
        image = Image.merge('RGBA', [c.point(lambda v: int(v * 0.8)) for c in (red, green, blue)] + [alpha])
    return image


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    out, lua = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)

    sheet = Image.new('RGBA', SHEET, (0, 0, 0, 0))
    placed = {}
    drawn = sorted(((name, draw()) for name, draw in PIECES), key=lambda item: -item[1].height)
    x = y = GAP
    shelf = 0
    for name, piece in drawn:
        if x + piece.width + GAP > SHEET[0]:
            x, y, shelf = GAP, y + shelf + GAP, 0
        if y + piece.height + GAP > SHEET[1]:
            sys.exit('Legacy.tga is too small')
        sheet.paste(piece, (x, y))
        placed[name] = (x, x + piece.width, y, y + piece.height, piece.width / PX, piece.height / PX)
        x += piece.width + GAP
        shelf = max(shelf, piece.height)
    write_tga(sheet, os.path.join(out, 'Legacy.tga'))
    for name, draw in (('BgTrack', bg_track), ('BgChallenges', bg_challenges), ('BgTrees', bg_trees)):
        write_tga(draw(), os.path.join(out, name + '.tga'))
    for kind in ('Up', 'Down', 'Disabled'):
        write_tga(micro(kind), os.path.join(out, 'Micro%s.tga' % kind))

    lines = ['-- Generated by tc-lplus clientedits/mados/build_legacy_window_art.py, which draws every piece',
             '-- itself: { file, left, right, top, bottom, texture width, texture height, UI width, UI height }.',
             '-- Do not edit by hand.',
             'CenturionLegacyArt = {']
    for name in sorted(placed):
        left, right, top, bottom, ui_width, ui_height = placed[name]
        lines.append('\t%s = { "Legacy.tga", %d, %d, %d, %d, %d, %d, %g, %g },' % (
            name, left, right, top, bottom, SHEET[0], SHEET[1], ui_width, ui_height))
    lines.append('};')
    with open(lua, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('\n'.join(lines) + '\n')
    print('wrote', out, 'and', lua)


if __name__ == '__main__':
    main()
