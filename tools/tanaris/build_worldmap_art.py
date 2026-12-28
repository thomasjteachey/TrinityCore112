"""The world map of the Tanaris battleground (map 1620): the battlefield cut out of Blizzard's Tanaris map, fully revealed, with the Cores
and the oil wells of the War for Tanaris drawn on it.

    python build_worldmap_art.py <out folder>

Writes  Interface/WorldMap/TanarisBG/TanarisBG1..12.blp  and  DBFilesClient/WorldMapArea.dbc  (the installed client's table with row 9532's
box set to what the picture covers), and preview.png beside them. The two must ship together: the box places the player's arrow. Both belong
in patch-W, whose WorldMapArea wins over every other archive's.

Zone detail is baked in because the client draws no WorldMapOverlay for map 1620. The sheet is 1024x768 but the frame shows 1002x668 and does
not clip, so everything past that must be transparent. Site positions are those of SITES in BattlegroundTRTWar.cpp.
"""
import io, os, struct, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', 'bgmaps'), os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art']
from build_bg_worldmap_art import COLS, ROWS, TILE, SHEET_W, SHEET_H, VIS_W, VIS_H, write_blp2_dxt1
import chain

ROW, STOCK, NAME = 9532, 161, 'TanarisBG'
TOP, BOTTOM, LEFT = -6980.0, -9580.0, -1450.0                   # world X, X, Y of the picture's edges; the width follows from the frame
RIGHT = LEFT - (TOP - BOTTOM) * VIS_W / VIS_H
SITES = [(-9315, -3010, 'Alliance Core', 'A'), (-7246, -3761, 'Horde Core', 'H'), (-9200, -3560, 'Southern Well', 'W'), (-8580, -2940, 'Western Well', 'W'),
         (-8420, -3740, 'Central Well', 'W'), (-8100, -4020, 'Eastern Well', 'W'), (-7420, -3240, 'Northern Well', 'W')]
SS = 4                                                          # marks are drawn this much larger and scaled down


def table(d):
    n, f, r, s = struct.unpack_from('<4x4I', d); body = d[20 + n * r:]
    return n, f, r, lambda o: body[o:body.index(b'\0', o)].decode('latin1')


def zone_sheet(c):
    """Blizzard's Tanaris with every sub-zone revealed, and the box row 161 gives it."""
    blp = lambda n: Image.open(io.BytesIO(c.read(n))).convert('RGBA'); sheet = Image.new('RGBA', (SHEET_W, SHEET_H))
    for i in range(12): sheet.paste(blp('Interface\\WorldMap\\Tanaris\\Tanaris%d.blp' % (i + 1)), (i % COLS * TILE, i // COLS * TILE))
    d = c.read('DBFilesClient\\WorldMapOverlay.dbc'); n, f, r, text = table(d); seen = 0
    for i in range(n):
        v = struct.unpack_from('<%di' % f, d, 20 + i * r)
        if v[1] != STOCK: continue
        w, h, x, y = v[9:13]; k = 0; seen += 1
        for ty in range(0, h, TILE):
            for tx in range(0, w, TILE):
                k += 1; p = blp('Interface\\WorldMap\\Tanaris\\%s%d.blp' % (text(v[8]), k))
                sheet.alpha_composite(p.crop((0, 0, min(TILE, w - tx), min(TILE, h - ty))), (x + tx, y + ty))
    assert seen == 20, seen
    return sheet


def marks(size, c):
    """The Cores and wells, on a clear sheet of the frame's size."""
    img = Image.new('RGBA', (size[0] * SS, size[1] * SS)); d = ImageDraw.Draw(img)
    font = ImageFont.truetype(io.BytesIO(c.read('Fonts\\FRIZQT__.TTF')), 15 * SS)
    ink, line = (32, 20, 8, 255), 2 * SS
    for wx, wy, label, kind in SITES:
        x = (LEFT - wy) / (LEFT - RIGHT) * size[0] * SS; y = (TOP - wx) / (TOP - BOTTOM) * size[1] * SS
        if kind == 'W':                                         # an oil derrick
            r = 13 * SS; d.ellipse((x - r, y - r, x + r, y + r), fill=(226, 188, 104, 255), outline=ink, width=line)
            t, b, a = y - 8 * SS, y + 8 * SS, 6 * SS
            d.line((x - a, b, x, t, x + a, b), fill=ink, width=line, joint='curve')
            for q in (0.45, 0.8): d.line((x - a * q, t + (b - t) * q, x + a * q, t + (b - t) * q), fill=ink, width=line)
        else:                                                   # a keep on the side's colour
            r = 19 * SS; d.ellipse((x - r, y - r, x + r, y + r), fill=(38, 84, 176, 255) if kind == 'A' else (168, 30, 24, 255), outline=ink, width=line)
            g, u = (250, 214, 110, 255), SS
            d.polygon([(x + a * u, y + b * u) for a, b in ((-10, 10), (-10, -9), (-6, -9), (-6, -5), (-2, -5), (-2, -9), (2, -9), (2, -5), (6, -5), (6, -9), (10, -9), (10, 10),
                                                          (3, 10), (3, 3), (-3, 3), (-3, 10))], fill=g)
        d.text((x, y + r + 11 * SS), label, font=font, anchor='mm', fill=(255, 236, 178, 255), stroke_width=int(1.5 * SS), stroke_fill=ink)
    return img.resize(size, Image.LANCZOS)


def main(out):
    c = chain.Chain(); d = bytearray(c.read('DBFilesClient\\WorldMapArea.dbc')); n, f, r, text = table(d)
    at = {struct.unpack_from('<i', d, 20 + i * r)[0]: 20 + i * r for i in range(n)}
    zl, zr, zt, zb = struct.unpack_from('<4f', d, at[STOCK] + 16); assert text(struct.unpack_from('<i', d, at[ROW] + 12)[0]) == NAME
    box = ((zl - LEFT) / (zl - zr) * VIS_W, (zt - TOP) / (zt - zb) * VIS_H, (zl - RIGHT) / (zl - zr) * VIS_W, (zt - BOTTOM) / (zt - zb) * VIS_H)
    print('cut %s, enlarged %.2fx; box left %.1f right %.1f top %.1f bottom %.1f' % (tuple(round(v) for v in box), VIS_W / (box[2] - box[0]), LEFT, RIGHT, TOP, BOTTOM))
    pic = zone_sheet(c).resize((VIS_W, VIS_H), Image.LANCZOS, box=box).filter(ImageFilter.UnsharpMask(1.6, 70, 2)); pic.putalpha(255)
    pic.alpha_composite(marks((VIS_W, VIS_H), c)); sheet = Image.new('RGBA', (SHEET_W, SHEET_H)); sheet.paste(pic, (0, 0))
    struct.pack_into('<4f', d, at[ROW] + 16, LEFT, RIGHT, TOP, BOTTOM)
    art, dbc = os.path.join(out, 'Interface', 'WorldMap', NAME), os.path.join(out, 'DBFilesClient')
    for p in (art, dbc): os.makedirs(p, exist_ok=True)
    open(os.path.join(dbc, 'WorldMapArea.dbc'), 'wb').write(d)
    for i in range(COLS * ROWS):
        x, y = i % COLS * TILE, i // COLS * TILE; write_blp2_dxt1(sheet.crop((x, y, x + TILE, y + TILE)), os.path.join(art, '%s%d.blp' % (NAME, i + 1)))
    back = Image.new('RGBA', (SHEET_W, SHEET_H))                # the preview is read back from the files
    for i in range(COLS * ROWS): back.paste(Image.open(os.path.join(art, '%s%d.blp' % (NAME, i + 1))).convert('RGBA'), (i % COLS * TILE, i // COLS * TILE))
    a = back.getchannel('A'); assert a.crop((0, 0, VIS_W, VIS_H)).getextrema() == (255, 255), 'holes in the map'
    print('past the frame, alpha', a.crop((VIS_W + 2, 0, SHEET_W, SHEET_H)).getextrema(), a.crop((0, VIS_H, SHEET_W, SHEET_H)).getextrema())
    g = Image.new('RGBA', back.size, (110, 110, 110, 255)); g.alpha_composite(back); g.convert('RGB').save(os.path.join(os.path.dirname(out.rstrip('/\\')), 'preview.png'))


if __name__ == '__main__': main(sys.argv[1])
