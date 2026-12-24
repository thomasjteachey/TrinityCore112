#!/usr/bin/env python3
"""Draw the art for Mados's damage meter.

Everything here is drawn by this script: no pixels come from another game's files. It writes

  <out>/DamageMeter.tga   one sheet with the header's pieces: the settings cog (rest, hover,
                          pressed), the arrow beside the type name, the corner size grip (rest,
                          hover, pressed) and the minimize / restore buttons (rest, pressed)
  <out>/Bar.tga           the fill of a row's bar (white, tinted by the row's colour)
  <lua>                   CenturionDamageMeterArt = { name = { file, left, right, top, bottom,
                          UI width, UI height } }  (texture coordinates 0..1)

usage: build_damage_meter_art.py <out dir> <lua file>

<out dir> mirrors the MPQ path: ...\\Interface\\Centurion\\DamageMeter. The TGAs go into the Mados
patch-R there. The pieces are drawn at twice their UI size.
"""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build_combined_bags_art import write_tga  # noqa: E402

SHEET = (256, 128)
OVER = 4            # every piece is drawn this much larger, then scaled down

BRASS = (214, 190, 132)
BRASS_LIGHT = (255, 236, 176)
BRASS_DARK = (150, 130, 86)
INK = (16, 15, 18)


def canvas(w, h):
    return Image.new('RGBA', (w * OVER, h * OVER), (0, 0, 0, 0))


def finish(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def gear(size, colour, alpha=255, shift=0, glow=False):
    """A cog: eight square teeth on a ring with an open hub."""
    im = canvas(size, size)
    d = ImageDraw.Draw(im)
    c = size * OVER / 2 + shift * OVER
    outer, root, hub = size * OVER * 0.44, size * OVER * 0.33, size * OVER * 0.14
    points = []
    teeth = 8
    for i in range(teeth):
        a0 = (i / teeth) * 2 * math.pi
        step = 2 * math.pi / teeth
        for frac, r in ((0.00, root), (0.14, outer), (0.42, outer), (0.56, root)):
            a = a0 + frac * step
            points.append((c + math.cos(a) * r, c + math.sin(a) * r))
    d.polygon(points, fill=colour + (alpha,))
    d.ellipse((c - hub, c - hub, c + hub, c + hub), fill=(0, 0, 0, 0))
    # a dark rim so it reads on any background
    edge = im.getchannel('A').filter(ImageFilter.MaxFilter(OVER * 2 + 1))
    rim = Image.new('RGBA', im.size, INK + (0,))
    rim.putalpha(edge.point(lambda v: v * 200 // 255))
    out = Image.alpha_composite(rim, im)
    if glow:
        # the hover piece is drawn additively over the resting one
        soft = im.filter(ImageFilter.GaussianBlur(OVER * 1.5))
        out = Image.alpha_composite(soft, im)
        out.putalpha(out.getchannel('A').point(lambda v: v * 110 // 255))
    return finish(out, size, size)


def arrow(size):
    """A small chevron pointing down."""
    im = canvas(size, size)
    d = ImageDraw.Draw(im)
    s = size * OVER
    pts = [(s * 0.22, s * 0.36), (s * 0.50, s * 0.66), (s * 0.78, s * 0.36)]
    d.line(pts, fill=INK + (220,), width=int(OVER * 5.5), joint='curve')
    d.line(pts, fill=BRASS + (255,), width=int(OVER * 3), joint='curve')
    return finish(im, size, size)


def grip(size, colour, alpha=255):
    """Three slanted strokes in the bottom right corner."""
    im = canvas(size, size)
    d = ImageDraw.Draw(im)
    s = size * OVER
    for k, reach in enumerate((0.78, 0.52, 0.26)):
        a = (s * (1 - reach) - OVER, s - OVER * 3)
        b = (s - OVER * 3, s * (1 - reach) - OVER)
        d.line((a, b), fill=INK + (alpha * 200 // 255,), width=OVER * 5)
        d.line((a, b), fill=colour + (alpha,), width=OVER * 2)
    return finish(im, size, size)


def window_button(w, h, plus, pressed):
    """The minimize (a bar) and restore (a cross) buttons: a small dark plate with a brass rim."""
    im = canvas(w, h)
    d = ImageDraw.Draw(im)
    W, H = w * OVER, h * OVER
    pad = OVER * 3
    rim = BRASS_DARK if pressed else BRASS
    face = (30, 28, 32) if pressed else (46, 43, 48)
    d.rounded_rectangle((pad, pad, W - pad, H - pad), radius=OVER * 5, fill=INK + (255,))
    d.rounded_rectangle((pad + OVER, pad + OVER, W - pad - OVER, H - pad - OVER), radius=OVER * 4,
                        fill=rim + (255,))
    d.rounded_rectangle((pad + OVER * 3, pad + OVER * 3, W - pad - OVER * 3, H - pad - OVER * 3),
                        radius=OVER * 3, fill=face + (255,))
    cx, cy = W / 2, H / 2 + (OVER if pressed else 0)
    arm, thick = W * 0.19, OVER * 1.6
    glyph = BRASS_DARK if pressed else BRASS_LIGHT
    d.rectangle((cx - arm, cy - thick, cx + arm, cy + thick), fill=glyph + (255,))
    if plus:
        d.rectangle((cx - thick, cy - arm, cx + thick, cy + arm), fill=glyph + (255,))
    return finish(im, w, h)


def bar(w, h):
    """A bar fill: bright along the top, a soft shade toward the bottom."""
    im = Image.new('RGBA', (w, h), (255, 255, 255, 255))
    px = im.load()
    for y in range(h):
        t = y / (h - 1)
        shade = 1.0 - 0.30 * t * t + 0.10 * math.exp(-((t - 0.18) / 0.12) ** 2)
        v = max(0, min(255, int(232 * shade)))
        for x in range(w):
            px[x, y] = (v, v, v, 255)
    return im


def main():
    out, lua = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)

    # name -> (image, x, y) on the sheet; a gap of 4 keeps neighbours from bleeding when filtered
    pieces = {}
    x = 2
    for name, image in (('Gear', gear(40, BRASS)),
                        ('GearHover', gear(40, BRASS_LIGHT, glow=True)),
                        ('GearDown', gear(40, BRASS_DARK, shift=1)),
                        ('Arrow', arrow(24))):
        pieces[name] = (image, x, 2)
        x += image.width + 4
    x = 2
    for name, image in (('Grip', grip(36, BRASS, 200)),
                        ('GripHover', grip(36, BRASS_LIGHT, 120)),
                        ('GripDown', grip(36, BRASS_DARK, 255))):
        pieces[name] = (image, x, 46)
        x += image.width + 4
    x = 2
    for name, image in (('Collapse', window_button(36, 38, False, False)),
                        ('CollapseDown', window_button(36, 38, False, True)),
                        ('Expand', window_button(36, 38, True, False)),
                        ('ExpandDown', window_button(36, 38, True, True))):
        pieces[name] = (image, x, 86)
        x += image.width + 4

    sheet = Image.new('RGBA', SHEET, (0, 0, 0, 0))
    for image, px, py in pieces.values():
        sheet.paste(image, (px, py))
    write_tga(sheet, os.path.join(out, 'DamageMeter.tga'))
    write_tga(bar(64, 32), os.path.join(out, 'Bar.tga'))

    lines = ['-- Generated by tc-lplus clientedits/mados/build_damage_meter_art.py, which draws every',
             '-- piece itself: { file, left, right, top, bottom, UI width, UI height }. Do not edit by hand.',
             'CenturionDamageMeterArt = {',
             '\tBar = { "Bar.tga", 0, 1, 0, 1, 64, 32 },']
    for name in sorted(pieces):
        image, px, py = pieces[name]
        lines.append('\t%s = { "DamageMeter.tga", %.6f, %.6f, %.6f, %.6f, %g, %g },' % (
            name, px / SHEET[0], (px + image.width) / SHEET[0], py / SHEET[1], (py + image.height) / SHEET[1],
            image.width / 2, image.height / 2))
    lines.append('};')
    open(lua, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')
    print('wrote', out, 'and', lua)


if __name__ == '__main__':
    main()
