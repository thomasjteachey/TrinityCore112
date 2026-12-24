#!/usr/bin/env python3
"""Draw the art of Mados's Click Cast Bindings window.

Everything here is drawn by this script from shapes and colours of its own: no pixels come from
another game's files. It writes

  <out>/ClickCast.tga   the sheet: window border, portrait ring and mouse emblem, list rows,
                        slot and icon glows, thin scroll bar, round buttons, help and delete glyphs
  <out>/Tutorial.tga    the picture in the "About Click Cast Bindings" box
  <out>/Bg.tga          the window's dark stone fill
  <lua>                 CenturionClickBindingsArt = { name = { file, left, right, top, bottom,
                        texture width, texture height, UI width, UI height } }

usage: build_click_cast_art.py <out dir> <lua file>

<out dir> mirrors the MPQ path: ...\\Interface\\Centurion\\ClickCast. The TGAs go into the Mados
patch-R there. Everything is drawn at twice its UI size.
"""
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

S = 2                       # pixels per UI unit
BRONZE_LIGHT = (0.80, 0.68, 0.44)
BRONZE = (0.47, 0.38, 0.23)
BRONZE_DARK = (0.17, 0.13, 0.08)
INK = (0.04, 0.035, 0.03)
GOLD = (1.00, 0.80, 0.30)
PALE_GOLD = (0.88, 0.78, 0.48)
GREEN = (0.45, 0.95, 0.35)


class Art:
    """A canvas in UI units (y down), painted with signed distances."""

    def __init__(self, width, height):
        self.w, self.h = width, height
        xs = (np.arange(width * S) + 0.5) / S
        ys = (np.arange(height * S) + 0.5) / S
        self.x, self.y = np.meshgrid(xs, ys)
        self.rgb = np.zeros((height * S, width * S, 3))
        self.a = np.zeros((height * S, width * S))

    def paint(self, mask, colour, alpha=1.0):
        """Lay colour over the canvas where mask (0..1) says so. colour: a triple or HxWx3."""
        m = np.clip(mask * alpha, 0, 1)
        colour = np.broadcast_to(np.asarray(colour, dtype=float), self.rgb.shape)
        out = m + self.a * (1 - m)
        safe = np.where(out > 0, out, 1)
        self.rgb = (colour * m[..., None] + self.rgb * (self.a * (1 - m))[..., None]) / safe[..., None]
        self.a = out

    def image(self):
        data = np.dstack([np.clip(self.rgb, 0, 1), np.clip(self.a, 0, 1)[..., None]])
        return Image.fromarray((data * 255 + 0.5).astype(np.uint8), 'RGBA')


def box(art, x0, y0, x1, y1, radius=0.0):
    """Signed distance to a rounded box: negative inside."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    qx = np.abs(art.x - cx) - ((x1 - x0) / 2 - radius)
    qy = np.abs(art.y - cy) - ((y1 - y0) / 2 - radius)
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - radius


def disc(art, cx, cy, radius):
    return np.hypot(art.x - cx, art.y - cy) - radius


def turned_box(art, cx, cy, half_w, half_h, radius, degrees):
    """A rounded box turned about its centre."""
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    dx, dy = art.x - cx, art.y - cy
    qx = np.abs(dx * c + dy * s) - (half_w - radius)
    qy = np.abs(-dx * s + dy * c) - (half_h - radius)
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - radius


def fill(d):
    """Coverage of a shape from its signed distance, one pixel of soft edge."""
    return np.clip(0.5 - d * S, 0, 1)


def band(d, inner, outer):
    """Coverage of the strip inner <= d <= outer."""
    return fill(d - outer) * (1 - fill(d - inner))


def mix(a, b, t):
    t = np.clip(t, 0, 1)[..., None]
    return np.asarray(a, dtype=float) * (1 - t) + np.asarray(b, dtype=float) * t


def polygon(art, points):
    """Coverage of a polygon given in UI units."""
    over = 4
    im = Image.new('L', (art.w * S * over, art.h * S * over), 0)
    ImageDraw.Draw(im).polygon([(x * S * over, y * S * over) for x, y in points], fill=255)
    im = im.resize((art.w * S, art.h * S), Image.LANCZOS)
    return np.asarray(im, dtype=float) / 255


def bevel(art, d, width, lit=None):
    """Paint a metal rim of the given width inside the outline d = 0."""
    depth = np.clip(-d / width, 0, 1)
    ridge = 1 - np.abs(depth * 2 - 0.8)                       # brightest a little inside the rim
    colour = mix(BRONZE_DARK, BRONZE, ridge * 1.6)
    colour = colour + (np.asarray(BRONZE_LIGHT) - colour) * np.clip(ridge - 0.72, 0, 1)[..., None] * 3
    if lit is not None:
        colour = colour * lit[..., None]
    art.paint(band(d, -width, 0), colour)
    art.paint(band(d, -0.9, 0.1), INK, 0.85)
    art.paint(band(d, -width - 0.1, -width + 0.8), INK, 0.8)


# ---------------------------------------------------------------- pieces

def window(title_height=22):
    """The window's border with its title band. Cut into nine pieces of 32 by the Lua side."""
    art = Art(96, 96)
    d = box(art, 0, 0, 96, 96, 6)
    inside = fill(d + 5)
    shade = mix((0.21, 0.18, 0.14), (0.09, 0.08, 0.075), art.y / title_height)
    art.paint(inside * fill(art.y - title_height), shade)
    art.paint(inside * band(art.y - title_height, -1.2, 0), BRONZE_DARK)
    art.paint(inside * band(art.y - title_height, -0.1, 0.9), (0, 0, 0), 0.55)
    bevel(art, d, 5, lit=1.12 - 0.3 * art.y / 96)
    return art


def portrait_ring():
    """The ring round the window's portrait, with a soft shadow under it."""
    art = Art(84, 84)
    d = disc(art, 42, 42, 37)
    art.paint(np.exp(-np.clip(d, 0, None) / 2.2) * fill(-d - 0.5), (0, 0, 0), 0.55)
    art.paint(band(d, -8, 0), BRONZE)
    bevel(art, d, 7.5, lit=1.15 - 0.35 * art.y / 84)
    art.paint(band(d, -4.3, -3.5), BRONZE_LIGHT, 0.55)
    return art


def mouse(art, cx, cy, scale, lit=GOLD):
    """A computer mouse seen from above, its left button lit."""
    half_w, half_h = 11 * scale, 17 * scale
    body = box(art, cx - half_w, cy - half_h, cx + half_w, cy + half_h, 10 * scale)
    art.paint(fill(body - 1.2 * scale), INK, 0.9)
    shade = mix((0.90, 0.90, 0.88), (0.58, 0.58, 0.60), (art.y - (cy - half_h)) / (2 * half_h))
    art.paint(fill(body), shade)
    split = cy - 3 * scale
    left = fill(body) * fill(art.y - split) * fill(art.x - cx)
    art.paint(left, lit)
    art.paint(fill(body) * band(art.y - split, -0.6 * scale, 0.6 * scale), INK, 0.8)
    art.paint(fill(body) * fill(art.y - split) * band(art.x - cx, -0.6 * scale, 0.6 * scale), INK, 0.8)
    wheel = box(art, cx - 1.8 * scale, cy - 12 * scale, cx + 1.8 * scale, cy - 6 * scale, 1.8 * scale)
    art.paint(fill(wheel - 0.8 * scale), INK, 0.85)
    art.paint(fill(wheel), (0.35, 0.36, 0.40))


def mouse_portrait():
    art = Art(64, 64)
    d = disc(art, 32, 32, 31)
    glow = np.hypot(art.x - 26, art.y - 22) / 40
    art.paint(fill(d), mix((0.20, 0.27, 0.40), (0.04, 0.06, 0.10), glow))
    cable = box(art, 31, 2, 33, 16, 1)
    art.paint(fill(cable) * fill(d), (0.62, 0.62, 0.64))
    mouse(art, 32, 35, 1.0)
    return art


def row(kind):
    """A list row, 393 x 46: its plate, the glow under the pointer, or the outline of a new row."""
    art = Art(393, 46)
    d = box(art, 0.5, 0.5, 392.5, 45.5, 4)
    if kind == 'plate':
        art.paint(fill(d), mix((0.150, 0.145, 0.150), (0.085, 0.085, 0.095), art.y / 46), 0.94)
        art.paint(band(d, -2.0, -1.0) * fill(art.y - 4), (1, 1, 1), 0.07)
        art.paint(band(d, -1.0, 0), (0.34, 0.31, 0.26))
    elif kind == 'glow':
        strength = np.exp(-np.abs(d + 1) / 3.5) * 0.55 + fill(d) * 0.07
        art.paint(strength * fill(d), (1.0, 0.88, 0.60))
    else:
        strength = np.exp(-((d + 1.2) / 1.1) ** 2) + np.exp(-np.abs(d + 1.2) / 4.0) * 0.35
        art.paint(strength * fill(d), GREEN)
    return art


def slot_add():
    """The empty slot's icon: a dashed square with a plus."""
    art = Art(35, 35)
    d = box(art, 0.5, 0.5, 34.5, 34.5, 4)
    art.paint(fill(d), (0.06, 0.06, 0.07), 0.9)
    along = np.where(np.abs(art.x - 17.5) > np.abs(art.y - 17.5), art.y, art.x)
    dashes = (np.mod(along - 1.5, 6.4) < 3.8).astype(float)
    art.paint(band(d, -2.2, -0.6) * dashes, PALE_GOLD)
    plus = np.minimum(box(art, 9.5, 16, 25.5, 19, 1.2), box(art, 16, 9.5, 19, 25.5, 1.2))
    art.paint(fill(plus), PALE_GOLD)
    return art


def icon_glow():
    """A glowing frame for a 35 x 35 icon, drawn on a 56 x 56 cell."""
    art = Art(56, 56)
    d = box(art, 9.5, 9.5, 46.5, 46.5, 4)
    strength = np.exp(-(d / 1.3) ** 2) + np.exp(-np.abs(d) / 4.0) * np.where(d > 0, 0.55, 0.30)
    edge = np.clip(np.minimum(np.minimum(art.x, 56 - art.x), np.minimum(art.y, 56 - art.y)) / 3, 0, 1)
    art.paint(np.clip(strength, 0, 1) * edge, mix(GOLD, (1.0, 0.97, 0.82), np.exp(-(d / 1.0) ** 2)))
    return art


def track():
    art = Art(8, 32)
    d = box(art, 1, 0.5, 7, 31.5, 3)
    art.paint(fill(d), (0, 0, 0), 0.55)
    art.paint(band(d, -1.0, 0), (0.26, 0.25, 0.24))
    return art


def thumb(colour):
    art = Art(8, 32)
    d = box(art, 0.5, 0.5, 7.5, 31.5, 3.5)
    lit = 1.15 - 0.4 * np.abs(art.x - 3.2) / 4
    art.paint(fill(d), np.asarray(colour) * lit[..., None])
    art.paint(band(d, -0.9, 0.1), INK, 0.7)
    return art


def arrow(colour, press=0.0):
    """The scroll bar's step button, pointing up, 17 x 11."""
    art = Art(17, 11)
    points = [(8.5 + press, 1.8 + press), (14.6 + press, 8.6 + press), (2.4 + press, 8.6 + press)]
    art.paint(polygon(art, [(x, y + 0.9) for x, y in points]), INK, 0.8)
    art.paint(polygon(art, points), colour)
    return art


def round_ring():
    """The ring of the two round buttons, 44 x 44, for a 31 x 31 picture."""
    art = Art(44, 44)
    d = disc(art, 22, 22, 19.5)
    art.paint(np.exp(-np.clip(d, 0, None) / 1.4) * fill(-d - 0.5), (0, 0, 0), 0.5)
    art.paint(band(d, -4.5, 0), BRONZE)
    bevel(art, d, 4.2, lit=1.2 - 0.4 * art.y / 44)
    return art


def round_glow():
    art = Art(32, 32)
    r = np.hypot(art.x - 16, art.y - 16) / 15.5
    art.paint(np.clip(1 - r, 0, 1) ** 0.8 * 0.55, (1.0, 0.92, 0.70))
    return art


def help_glyph():
    """The "i" of the help button, 46 x 46."""
    art = Art(46, 46)
    d = disc(art, 23, 23, 19)
    art.paint(np.exp(-np.clip(d, 0, None) / 1.6) * fill(-d - 0.5), (0, 0, 0), 0.5)
    shine = np.hypot(art.x - 19, art.y - 16) / 26
    art.paint(fill(d), mix((0.30, 0.52, 0.92), (0.06, 0.16, 0.42), shine))
    bevel(art, d, 3.6, lit=1.2 - 0.4 * art.y / 46)
    white = (0.97, 0.97, 0.94)
    art.paint(fill(disc(art, 23, 14.6, 2.7)), white)
    art.paint(fill(box(art, 20.6, 19.4, 25.4, 32.6, 1.6)), white)
    return art


def delete_glyph():
    art = Art(16, 16)
    cross = np.minimum(turned_box(art, 8, 8, 6.6, 1.7, 1.2, 45), turned_box(art, 8, 8, 6.6, 1.7, 1.2, -45))
    art.paint(fill(cross - 1.0), INK, 0.9)
    art.paint(fill(cross), mix((1.0, 0.36, 0.26), (0.72, 0.08, 0.05), art.y / 16))
    return art


def tutorial():
    """The About box's picture, 484 x 226: a unit frame being clicked, room for text beside it."""
    art = Art(484, 226)
    cx, cy = 242, 113

    def at(x, y):                       # from the centre, y up
        return cx + x, cy - y

    whole = box(art, 0, 0, 484, 226, 3)
    centre = np.hypot((art.x - (cx - 110)) / 300, (art.y - cy) / 190)
    art.paint(fill(whole), mix((0.165, 0.160, 0.175), (0.045, 0.045, 0.055), centre))
    art.paint(band(whole, -1.0, 0), (0.30, 0.27, 0.22))
    for y in (52, -64):                 # hairlines under the heading and over the footnote
        lx, ly = at(0, y)
        fade = np.clip(1 - np.abs(art.x - lx) / 200, 0, 1)
        art.paint(band(art.y - ly, -0.5, 0.5) * fade, PALE_GOLD, 0.35)

    # the unit frame
    px, py = at(-206, 8)
    plate = box(art, px - 6, py - 22, px + 150, py + 24, 5)
    art.paint(fill(plate), (0.05, 0.05, 0.06), 0.85)
    art.paint(band(plate, -1.0, 0), BRONZE_DARK)
    nx, ny = at(-126, 21.5)
    name = box(art, nx - 60, ny - 9, nx + 60, ny + 9, 2)
    art.paint(fill(name), (0.11, 0.105, 0.10))
    art.paint(band(name, -1.0, 0), BRONZE)
    hx, hy = at(-126, 3.5)
    health = box(art, hx - 60, hy - 6.5, hx + 60, hy + 6.5, 1.5)
    art.paint(fill(health), mix((0.30, 0.92, 0.32), (0.07, 0.48, 0.12), (art.y - (hy - 6.5)) / 13))
    art.paint(band(health, -1.0, 0), INK)
    mx, my = at(-126, -10.5)
    mana = box(art, mx - 60, my - 4.5, mx + 60, my + 4.5, 1.5)
    art.paint(fill(mana), mix((0.36, 0.56, 1.0), (0.10, 0.20, 0.66), (art.y - (my - 4.5)) / 9))
    art.paint(band(mana, -1.0, 0), INK)
    face = disc(art, px + 6, py + 1, 25)
    art.paint(fill(face), mix((0.26, 0.30, 0.38), (0.08, 0.09, 0.13), (art.y - (py - 24)) / 50))
    head = disc(art, px + 6, py - 6, 8.5)
    shoulders = box(art, px - 10, py + 6, px + 22, py + 40, 13)
    art.paint(fill(np.minimum(head, shoulders)) * fill(face), (0.52, 0.56, 0.64))
    bevel(art, face, 4.0, lit=1.15 - 0.3 * (art.y - (py - 25)) / 50)

    # the pointer on the frame and the mouse that clicks
    tx, ty = at(-104, 6)
    pointer = [(0, 0), (0, 21), (5, 16.5), (8.6, 24.5), (11.8, 23), (8.2, 15.2), (15, 15.2)]
    art.paint(polygon(art, [(tx + x * 1.15 - 1.3, ty + y * 1.15 - 1.6) for x, y in pointer]), INK)
    art.paint(polygon(art, [(tx + x, ty + y) for x, y in pointer]), (0.97, 0.97, 0.95))
    gx, gy = at(-22, -16)
    for degrees in (-160, -125, -90):   # three short rays off the lit button
        rx = gx - 9 + math.cos(math.radians(degrees)) * 17
        ry = gy - 19 + math.sin(math.radians(degrees)) * 17
        art.paint(fill(turned_box(art, rx, ry, 4.0, 1.2, 1.1, degrees)), GOLD, 0.9)
    mouse(art, gx, gy, 1.55)
    return art


def stone(size=512):
    """The window's fill: dark stone, a few sizes of soft speckle."""
    rng = np.random.default_rng(20261224)
    total = np.zeros((size, size))
    for cells, weight in ((8, 0.50), (32, 0.28), (128, 0.14), (512, 0.08)):
        noise = rng.random((cells, cells))
        layer = Image.fromarray((noise * 255).astype(np.uint8), 'L').resize((size, size), Image.BICUBIC)
        total += np.asarray(layer, dtype=float) / 255 * weight
    total = (total - total.mean()) / total.std()
    grey = 0.092 + 0.016 * np.clip(total, -2.5, 2.5)
    rgb = np.dstack([grey * 1.00, grey * 0.99, grey * 1.06])
    data = np.dstack([np.clip(rgb, 0, 1), np.ones((size, size, 1))])
    return Image.fromarray((data * 255 + 0.5).astype(np.uint8), 'RGBA')


# ---------------------------------------------------------------- output

def write_tga(im, path):
    """Uncompressed 32-bit, bottom-left origin: what the 3.3.5 loader reads."""
    w, h = im.size
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, w, h, 32, 8)
    body = im.transpose(Image.FLIP_TOP_BOTTOM).tobytes('raw', 'BGRA')
    with open(path, 'wb') as out:
        out.write(header + body)


def pack(pieces, size=1024, gap=4):
    """Shelf-pack the pieces, tallest first. Returns the sheet and name -> pixel box."""
    sheet = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    boxes = {}
    x = y = shelf = 0
    for name, art in sorted(pieces.items(), key=lambda item: (-item[1].h, item[0])):
        im = art.image()
        if x + im.width > size:
            x, y, shelf = 0, y + shelf + gap, 0
        if y + im.height > size:
            raise SystemExit('ClickCast.tga is too small')
        sheet.paste(im, (x, y))
        boxes[name] = (x, x + im.width, y, y + im.height, art.w, art.h)
        x += im.width + gap
        shelf = max(shelf, im.height)
    return sheet, boxes


def main():
    out, lua = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    normal, over, down = (0.60, 0.54, 0.42), (0.86, 0.76, 0.52), (1.0, 0.88, 0.58)
    pieces = {
        'Window': window(),
        'PortraitRing': portrait_ring(),
        'PortraitMouse': mouse_portrait(),
        'LineBackground': row('plate'),
        'LineHighlight': row('glow'),
        'LineNew': row('new'),
        'IconAdd': slot_add(),
        'IconHighlight': icon_glow(),
        'Track': track(),
        'Thumb': thumb(normal),
        'ThumbOver': thumb(over),
        'ThumbDown': thumb(down),
        'Arrow': arrow(normal),
        'ArrowOver': arrow(over),
        'ArrowDown': arrow(down, press=0.5),
        'RoundRing': round_ring(),
        'RoundHighlight': round_glow(),
        'HelpI': help_glyph(),
        'DeleteX': delete_glyph(),
    }
    sheet, boxes = pack(pieces)
    write_tga(sheet, os.path.join(out, 'ClickCast.tga'))
    entries = {name: ('ClickCast.tga', l, r, t, b, sheet.width, sheet.height, w, h)
               for name, (l, r, t, b, w, h) in boxes.items()}

    picture = tutorial().image()
    page = Image.new('RGBA', (1024, 512), (0, 0, 0, 0))
    page.paste(picture, (0, 0))
    write_tga(page, os.path.join(out, 'Tutorial.tga'))
    entries['Tutorial'] = ('Tutorial.tga', 0, picture.width, 0, picture.height, 1024, 512, 484, 226)

    write_tga(stone(), os.path.join(out, 'Bg.tga'))
    entries['Bg'] = ('Bg.tga', 0, 512, 0, 512, 512, 512, 512, 512)

    lines = [
        '-- Generated by tc-lplus clientedits/mados/build_click_cast_art.py, which draws every piece',
        '-- itself: { file, left, right, top, bottom, texture width, texture height, UI width,',
        '-- UI height }. Do not edit by hand.',
        'CenturionClickBindingsArt = {',
    ]
    for name in sorted(entries):
        file, *numbers = entries[name]
        lines.append('\t%s = { "%s", %s },' % (name, file, ', '.join(str(n) for n in numbers)))
    lines.append('};')
    with open(lua, 'w', newline='\n') as handle:
        handle.write('\n'.join(lines) + '\n')
    print('wrote', len(entries), 'pieces to', out)


if __name__ == '__main__':
    main()
