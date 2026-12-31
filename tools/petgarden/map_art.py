"""The Pet Garden from above: its minimap tile, its world map and the rows that show them. All of it goes into patch-W.

  python map_art.py <client files of build_pets.py: out/client-W> <base tables>

The minimap is found through textures\\Minimap\\md5translate_centurion.trs, the list for our own maps (the client drops its last line, so a
dummy stands there). The world map is drawn from the same picture: 1002 x 668 of a 1024 x 768 sheet, clear beyond that."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.join(HERE, '..', 'arenas', 'topdown')
sys.path[:0] = [HERE, TOP, os.path.join(HERE, '..', 'arenas'), os.path.join(HERE, '..', '..', 'centurion', 'eternity', 'tools', 'forevercore'), r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools\forevercore']
import garden as g
import geo, texrender as tr, m2render as mr
from blp import write_blp2_dxt1
from dbcfile import Dbc, f2u

MAP, AREA, ROW, NAME = 1700, 30640, 9536, 'PetGarden'
SPOTS = [('Oranges', *g.FRUIT_TREES[0]), ('Melons', *g.FRUIT_TREES[1]), ('Pears', *g.FRUIT_TREES[2]), ('Apples', *g.FRUIT_TREES[3]), ('Bananas', *g.FRUIT_TREES[4]),
         ('Pond', 30, 10), ('Ring', *g.RING), ('Start', -40, 1), ('Cliff', 0, -47)]


def ground(x, y):
    """colour and height of the ground: the four textures by their weights, daylight, water over it"""
    rows, tex = [], [tr.texture(t) for t, _ in g.TEXTURES]
    h = np.empty(x.shape, np.float32); c = np.empty(x.shape + (3,), np.float32)
    for a in range(0, x.shape[0], 256):                                             # in strips: the whole tile at once is a lot of memory
        s = slice(a, a + 256); X, Y = x[s], y[s]
        H = g.height(X, Y); al = g.alphas(X, Y); w = [np.clip(1 - np.maximum.reduce(al), 0, 1), *al]
        col = np.zeros(X.shape + (3,))
        for t, k in zip(tex, w):
            n, m = t.shape[:2]; col += t[np.floor(-X / g.CHUNK * 8 % 1 * n).astype(int) % n, np.floor(-Y / g.CHUNK * 8 % 1 * m).astype(int) % m, :3] * k[..., None]
        col /= np.maximum(sum(w), 1e-6)[..., None]
        nx, ny = -(g.height(X + .5, Y) - g.height(X - .5, Y)), -(g.height(X, Y + .5) - g.height(X, Y - .5))
        lit = (nx * tr.LIGHT[0] + ny * tr.LIGHT[1] + tr.LIGHT[2]) / np.sqrt(nx * nx + ny * ny + 1)
        col *= (.5 + .8 * np.clip(lit, 0, 1))[..., None]
        wet = (H < g.WATER) & (g.pond(X, Y) < 1.3); deep = np.clip((g.WATER - H) / 3, 0, 1)[..., None]
        col = np.where(wet[..., None], col * (1 - .55 - .3 * deep) + np.array([.10, .36, .48]) * (.6 + .35 * deep), col)
        h[s], c[s] = np.where(wet, g.WATER, H), col
    return h, c


def picture(x_top, y_left, width, height, pixel):
    ras = tr.TexRaster(x_top + g.CENTRE[0], y_left + g.CENTRE[1], width, height, pixel, 500)
    x = x_top - (np.arange(ras.h) + .5) * pixel; y = y_left - (np.arange(ras.w) + .5) * pixel
    X, Y = np.meshgrid(x, y, indexing='ij')
    ras.z, ras.rgb = ground(X, Y)
    for m, px, py, z, o, s in g.props():
        if abs(px - (x_top - height / 2)) > height / 2 + 15 or abs(py - (y_left - width / 2)) > width / 2 + 15: continue
        model = mr.load_m2(m)
        if model:
            wx, wy = g.world(px, py)
            mr.draw_m2(ras, model, geo.placement_to_world((g.ZP - wy, z, g.ZP - wx), (0, (o + 180) % 360, 0), s))
    c = ras.rgb * .7 + ras.rgb.mean(axis=2, keepdims=True) * .3                      # the client's grass is loud from above
    return Image.fromarray((np.clip(c ** .9 * 1.05, 0, 1) * 255).astype(np.uint8))


def minimap(out):
    big = picture(g.TILE / 2, g.TILE / 2, g.TILE, g.TILE, g.TILE / 1024).resize((512, 512), Image.LANCZOS)
    d = os.path.join(out, 'textures', 'Minimap'); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, 'petgarden_32_32.blp'), 'wb').write(write_blp2_dxt1(big, with_mips=False))
    # The tiles around it, its mirror image: from the garden one sees a strip of forest there. They have to be listed: clients up to runtime
    # 1.00096 lose the minimap for good when somebody crosses the middle of a tile whose neighbours have no picture.
    small = big.resize((256, 256), Image.LANCZOS); across, down = small.transpose(Image.FLIP_LEFT_RIGHT), small.transpose(Image.FLIP_TOP_BOTTOM)
    for name, tile in ('across', across), ('down', down), ('both', across.transpose(Image.FLIP_TOP_BOTTOM)):
        open(os.path.join(d, 'petgarden_%s.blp' % name), 'wb').write(write_blp2_dxt1(tile, with_mips=False))
    return big


def listing(out, base):
    lines = [l for l in open(os.path.join(base, 'md5translate_centurion.trs'), 'rb').read().decode('latin1').split('\r\n') if l]
    if 'dir: %s' % NAME not in lines:
        lines.append('dir: %s' % NAME)
        for x in 31, 32, 33:
            for y in 31, 32, 33:
                lines.append('%s\\map%d_%d.blp\tpetgarden_%s.blp' % (NAME, x, y, '32_32' if x == y == 32 else 'down' if x == 32 else 'across' if y == 32 else 'both'))
        lines.append('%s\\end.blp\tend.blp' % NAME)
    open(os.path.join(out, 'textures', 'Minimap', 'md5translate_centurion.trs'), 'wb').write(('\r\n'.join(lines) + '\r\n').encode('latin1'))


def world_map(out, base):
    W, H, high = 1002, 668, 152.0; wide = high * W / H
    art = picture(high / 2, wide / 2 + 0, wide, high, high / H / 2).resize((W, H), Image.LANCZOS)
    art = Image.blend(art, art.filter(ImageFilter.ModeFilter(5)), .65)              # brushed rather than photographed
    a = np.asarray(art, np.float32) / 255
    yy, xx = np.meshgrid(np.linspace(high / 2, -high / 2, H), np.linspace(wide / 2, -wide / 2, W), indexing='ij')
    paper = np.array([.80, .70, .50]) * (1 + .035 * g.noise(xx, yy, 9)[..., None] + .02 * g.noise(yy, xx, 31)[..., None])
    outside = np.clip((g.rim(yy, xx) - 1.02) / .28, 0, 1)[..., None]
    a = a * (1 - outside) + paper * outside
    frame = np.minimum.reduce([np.arange(W)[None, :] * np.ones((H, 1)), np.arange(W)[None, ::-1] * np.ones((H, 1)), np.arange(H)[:, None] * np.ones((1, W)), np.arange(H)[::-1, None] * np.ones((1, W))])
    a *= (.72 + .28 * np.clip(frame / 46, 0, 1))[..., None]
    art = Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)); pen = ImageDraw.Draw(art)
    font = ImageFont.truetype(r'C:\Windows\Fonts\pala.ttf', 21)
    for text, x, y in SPOTS:
        at = ((wide / 2 - y) / wide * W, (high / 2 - x) / high * H + (0 if text in ('Pond', 'Ring') else 25))
        pen.text(at, text, font=font, anchor='mm', fill=(255, 240, 205), stroke_width=3, stroke_fill=(52, 34, 14))
    sheet = Image.new('RGBA', (1024, 768), (0, 0, 0, 0)); sheet.paste(art.convert('RGBA'), (0, 0))
    d = os.path.join(out, 'Interface', 'WorldMap', NAME); os.makedirs(d, exist_ok=True)
    for k in range(12):
        tile = sheet.crop((k % 4 * 256, k // 4 * 256, k % 4 * 256 + 256, k // 4 * 256 + 256))
        open(os.path.join(d, '%s%d.blp' % (NAME, k + 1)), 'wb').write(dxt1_clear(tile))
    t = Dbc(os.path.join(base, 'WorldMapArea.dbc')); t.rows = [r for r in t.rows if r[1] != MAP]
    assert all(r[0] != ROW for r in t.rows)
    cx, cy = g.CENTRE
    # left and right are world Y, top and bottom world X
    t.rows.append([ROW, MAP, AREA, t.add_string(NAME), f2u(cy + wide / 2), f2u(cy - wide / 2), f2u(cx + high / 2), f2u(cx - high / 2), 0xffffffff, 0, 0])
    os.makedirs(os.path.join(out, 'DBFilesClient'), exist_ok=True); t.save(os.path.join(out, 'DBFilesClient', 'WorldMapArea.dbc'))
    return art


def dxt1_clear(tile):
    """BLP2 DXT1 with one bit of alpha: Pillow's own encoder keeps the clear part clear"""
    import io, struct
    f = io.BytesIO(); tile.save(f, 'DDS', pixel_format='DXT1'); data = f.getvalue()[128:]
    head = bytearray(b'BLP2' + struct.pack('<I4B2I', 1, 2, 1, 0, 0, *tile.size)); offsets = [1172] + [0] * 15; sizes = [len(data)] + [0] * 15
    return bytes(head + struct.pack('<16I', *offsets) + struct.pack('<16I', *sizes) + bytes(1024)) + data


if __name__ == '__main__':
    out, base = sys.argv[1:3]
    small = minimap(out); listing(out, base); art = world_map(out, base)
    if len(sys.argv) > 3: small.resize((668, 668)).save(sys.argv[3] + '_minimap.png'); art.save(sys.argv[3] + '_worldmap.png')
