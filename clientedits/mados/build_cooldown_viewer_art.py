#!/usr/bin/env python3
"""Draw the Cooldown Viewer's art for Mados.

Every piece is drawn here, from shapes and gradients: nothing is read from
another game's files. The output is one 3.3.5-loadable TGA and the Lua table
of where each piece sits in it:

  <out>/CooldownViewer.tga
  <lua>   CenturionCooldownViewerArt = { name = { file, l, r, t, b, w, h, uiW, uiH } }

usage: build_cooldown_viewer_art.py <out dir> <lua file>

The TGA belongs in the Mados patch at Interface\\Centurion\\CooldownViewer\\;
<out dir> is normally
D:\\mados-forever\\art\\cooldown-viewer\\Interface\\Centurion\\CooldownViewer.

Pieces:
  IconBorder     the dark bevelled ring round an icon; it overhangs the icon
  IconFlash      a soft warm glow, drawn additively as a cooldown ends
  SlotEmpty      an empty slot of the settings window
  AlertMark      the little gold bell on an icon that has an alert
  Pip            the bright sliver at the end of a bar's filling
  BarFill        a bar's filling, light grey so the bar's colour tints it
  BarBackground  the dark trough behind the filling
  BarFrame       the thin outline round a bar
"""
import math
import os
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SS = 4            # every piece is drawn this many times larger, then shrunk
SHEET = (512, 128)
GAP = 2


def canvas(width, height):
    return Image.new('RGBA', (width * SS, height * SS), (0, 0, 0, 0))


def shrink(image):
    return image.resize((image.width // SS, image.height // SS), Image.LANCZOS)


def rounded_mask(width, height, inset, radius):
    """An 8-bit mask of a rounded rectangle `inset` pixels inside the piece."""
    mask = Image.new('L', (width * SS, height * SS), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (inset * SS, inset * SS, (width - inset) * SS - 1, (height - inset) * SS - 1),
        radius=max(0, radius) * SS, fill=255)
    return mask


def ring_mask(width, height, outer_inset, thickness, radius):
    outer = rounded_mask(width, height, outer_inset, radius)
    inner = rounded_mask(width, height, outer_inset + thickness, radius - thickness)
    return ImageChops.subtract(outer, inner)


def vertical_gradient(width, height, stops):
    """stops: [(position 0..1, (r, g, b, a)), ...] from top to bottom."""
    column = Image.new('RGBA', (1, height * SS))
    pixels = column.load()
    for y in range(height * SS):
        t = y / max(1, height * SS - 1)
        for index in range(len(stops) - 1):
            (t0, c0), (t1, c1) = stops[index], stops[index + 1]
            if t0 <= t <= t1:
                f = (t - t0) / max(1e-6, t1 - t0)
                pixels[0, y] = tuple(int(round(c0[i] + (c1[i] - c0[i]) * f)) for i in range(4))
                break
    return column.resize((width * SS, height * SS))


def tinted(mask, colour):
    image = Image.new('RGBA', mask.size, colour[:3] + (0,))
    image.putalpha(mask.point(lambda value: value * colour[3] // 255))
    return image


def icon_border():
    width = height = 64
    image = canvas(width, height)
    # a soft shadow under the ring
    shadow = ring_mask(width, height, 1, 8, 11).filter(ImageFilter.GaussianBlur(2.2 * SS))
    image = Image.alpha_composite(image, tinted(shadow, (0, 0, 0, 150)))
    # the ring: near black, lit from above
    ring = ring_mask(width, height, 3, 6, 9)
    body = vertical_gradient(width, height, [(0, (58, 56, 60, 255)), (0.5, (24, 23, 26, 255)), (1, (10, 10, 12, 255))])
    body.putalpha(ring)
    image = Image.alpha_composite(image, body)
    # a thin warm line along its inner edge, a cold one along the outer
    image = Image.alpha_composite(image, tinted(ring_mask(width, height, 8, 1, 4), (150, 132, 96, 190)))
    image = Image.alpha_composite(image, tinted(ring_mask(width, height, 3, 1, 9), (96, 98, 108, 150)))
    return shrink(image)


def icon_flash():
    width = height = 64
    glow = ring_mask(width, height, 5, 7, 8).filter(ImageFilter.GaussianBlur(3.0 * SS))
    fill = rounded_mask(width, height, 8, 5).filter(ImageFilter.GaussianBlur(4.0 * SS))
    image = Image.alpha_composite(canvas(width, height), tinted(fill, (255, 236, 190, 90)))
    image = Image.alpha_composite(image, tinted(glow, (255, 246, 214, 255)))
    return shrink(image)


def slot_empty():
    width = height = 64
    image = canvas(width, height)
    body = vertical_gradient(width, height, [(0, (12, 12, 14, 200)), (1, (30, 29, 33, 170))])
    body.putalpha(ImageChops.multiply(body.getchannel('A'), rounded_mask(width, height, 2, 7)))
    image = Image.alpha_composite(image, body)
    image = Image.alpha_composite(image, tinted(ring_mask(width, height, 2, 2, 7), (92, 88, 80, 210)))
    return shrink(image)


def alert_mark():
    width = height = 16
    image = canvas(width, height)
    draw = ImageDraw.Draw(image)
    s = SS
    outline, gold, light = (36, 22, 4, 255), (255, 204, 40, 255), (255, 240, 170, 255)
    # a bell: dome, flared skirt, clapper
    draw.ellipse((3.2 * s, 1.5 * s, 12.8 * s, 11 * s), fill=outline)
    draw.polygon([(1.6 * s, 12.6 * s), (14.4 * s, 12.6 * s), (12.2 * s, 6 * s), (3.8 * s, 6 * s)], fill=outline)
    draw.ellipse((6 * s, 11.6 * s, 10 * s, 15.2 * s), fill=outline)
    draw.ellipse((4.4 * s, 2.7 * s, 11.6 * s, 10 * s), fill=gold)
    draw.polygon([(3.4 * s, 11.4 * s), (12.6 * s, 11.4 * s), (11.2 * s, 6.5 * s), (4.8 * s, 6.5 * s)], fill=gold)
    draw.ellipse((7 * s, 12.2 * s, 9 * s, 14.2 * s), fill=gold)
    draw.ellipse((5.6 * s, 3.8 * s, 8 * s, 6.6 * s), fill=light)
    return shrink(image)


def pip():
    width, height = 16, 64
    image = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    pixels = image.load()
    for y in range(height):
        along = 1 - abs((y + 0.5) / height * 2 - 1) ** 3          # fades at both ends
        for x in range(width):
            across = math.exp(-(((x + 0.5) - width / 2) / 2.1) ** 2)
            core = math.exp(-(((x + 0.5) - width / 2) / 0.9) ** 2)
            alpha = int(255 * min(1, across * along))
            pixels[x, y] = (255, int(232 + 23 * core), int(190 + 65 * core), alpha)
    return image


def bar_fill():
    width, height = 256, 16
    return shrink(vertical_gradient(width, height, [
        (0, (255, 255, 255, 255)), (0.18, (236, 236, 236, 255)), (0.5, (188, 188, 188, 255)),
        (0.82, (150, 150, 150, 255)), (1, (118, 118, 118, 255))]))


def bar_background():
    width, height = 256, 16
    return shrink(vertical_gradient(width, height, [
        (0, (4, 4, 6, 215)), (0.4, (18, 18, 22, 190)), (1, (34, 33, 38, 175))]))


def bar_frame():
    width, height = 256, 32
    image = canvas(width, height)
    shadow = ring_mask(width, height, 0, 4, 5).filter(ImageFilter.GaussianBlur(1.2 * SS))
    image = Image.alpha_composite(image, tinted(shadow, (0, 0, 0, 140)))
    body = vertical_gradient(width, height, [(0, (62, 60, 64, 255)), (1, (14, 14, 16, 255))])
    body.putalpha(ring_mask(width, height, 1, 3, 4))
    image = Image.alpha_composite(image, body)
    image = Image.alpha_composite(image, tinted(ring_mask(width, height, 3, 1, 2), (150, 132, 96, 170)))
    return shrink(image)


# name -> (drawing, UI width, UI height)
PIECES = [
    ('IconBorder', icon_border, 64, 64),
    ('IconFlash', icon_flash, 64, 64),
    ('SlotEmpty', slot_empty, 64, 64),
    ('Pip', pip, 6, 27),
    ('AlertMark', alert_mark, 12, 12),
    ('BarFrame', bar_frame, 226, 25),
    ('BarFill', bar_fill, 220, 19),
    ('BarBackground', bar_background, 220, 19),
]


def write_tga(image, path):
    """Uncompressed 32-bit, bottom-left origin: what the 3.3.5 loader reads."""
    width, height = image.size
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, width, height, 32, 8)
    body = image.transpose(Image.FLIP_TOP_BOTTOM).tobytes('raw', 'BGRA')
    with open(path, 'wb') as handle:
        handle.write(header + body)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    out, lua = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)

    sheet = Image.new('RGBA', SHEET, (0, 0, 0, 0))
    placed = {}
    x = y = GAP
    shelf = 0
    for name, draw, ui_width, ui_height in PIECES:
        piece = draw()
        if x + piece.width + GAP > SHEET[0]:
            x, y, shelf = GAP, y + shelf + GAP, 0
        if y + piece.height + GAP > SHEET[1]:
            sys.exit('CooldownViewer.tga is too small')
        sheet.paste(piece, (x, y))
        placed[name] = (x, x + piece.width, y, y + piece.height, ui_width, ui_height)
        x += piece.width + GAP
        shelf = max(shelf, piece.height)
    write_tga(sheet, os.path.join(out, 'CooldownViewer.tga'))
    sheet.save(os.path.join(out, 'CooldownViewer.preview.png'))

    lines = ['-- Generated by tc-lplus clientedits/mados/build_cooldown_viewer_art.py, which draws every',
             '-- piece itself: { file, left, right, top, bottom, texture width, texture height,',
             '-- UI width, UI height }. Do not edit by hand.',
             'CenturionCooldownViewerArt = {']
    for name in sorted(placed):
        left, right, top, bottom, ui_width, ui_height = placed[name]
        lines.append('\t%s = { "CooldownViewer.tga", %d, %d, %d, %d, %d, %d, %g, %g },' % (
            name, left, right, top, bottom, SHEET[0], SHEET[1], ui_width, ui_height))
    lines.append('};')
    with open(lua, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('\n'.join(lines) + '\n')
    print('wrote', out, 'and', lua)


if __name__ == '__main__':
    main()
