"""Client art of the Legacy reward track.

  python build_legacy_art.py --client <installed client>\\Data --out D:\\mados-forever\\art\\legacy [--preview x.png]

Writes, under their archive paths:
  - the Spectral Bear Tabard's textures and icon: drawn here (cloth outline from a stock 3.3.5 tabard);
  - the Spectral Bear mount: the stock 3.3.5 saddle bear in the material and skin of the stock
    3.3.5 Spectral Bear, without the rider and flag that model carries, its saddle tinted here.
No pixel, model or line of WoW Forever is used. Reads the client's archives, changes none of them.
"""
import argparse, io, math, os, struct, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps

TOOLS = os.environ.get('WOW_TOOLS', r'C:\Projects\Gamedev\wow\tools')
sys.path[:0] = [os.path.join(TOOLS, 'mpqpy'), os.path.join(TOOLS, 'recolor')]
import blp        # noqa: E402
import mpqread    # noqa: E402

STOCK = ['patch-3.MPQ', 'patch-2.MPQ', 'patch.MPQ', 'lichking.MPQ', 'expansion.MPQ', 'common-2.MPQ', 'common.MPQ']
BEAR = 'Creature\\NorthrendBearMount\\NorthrendBearMountBlizzcon'
MOUNT_DIR = 'Creature\\SpectralBearMount\\'
MOUNT = MOUNT_DIR + 'SpectralBearMount'
SADDLE = 'SpectralBearMountSaddle'
SKIN = 'SpectralBearMountSkin'
TABARD = 'Tabard_Legacy_SpectralBear_Chest_'
ICON = 'INV_Tabard_Legacy_SpectralBear'
S = 4                                   # supersampling

CLOTH, CLOTH_DARK, SIDE = (34, 48, 74), (16, 23, 40), (22, 31, 52)
TRIM, TRIM_LIGHT = (92, 170, 196), (178, 234, 246)
FUR, FUR_LIGHT, FUR_DARK, EYE = (96, 176, 204), (176, 230, 244), (34, 84, 116), (236, 255, 255)


class Stock:
    def __init__(self, data):
        self.archives = [mpqread.MPQ(os.path.join(data, n)) for n in STOCK if os.path.exists(os.path.join(data, n))]

    def get(self, name, need=True):
        for a in self.archives:
            if a.find(name) is not None:
                return a.extract(name)
        if need:
            raise SystemExit('not in the stock archives: ' + name)
        return None

    def image(self, name):
        return blp.Blp(self.get(name)).image().convert('RGBA')


def write(out, name, data):
    p = os.path.join(out, *name.split('\\'))
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, 'wb').write(data)
    print('%8d  %s' % (len(data), name))


def bear_head(size, cx, cy, r):
    """A frontal bear head on a transparent layer; symmetric, so half of it works on a mirrored texture."""
    im = Image.new('RGBA', size, (0, 0, 0, 0))
    d = ImageDraw.Draw(im)

    def ell(x, y, rx, ry, c):
        d.ellipse([cx + (x - rx) * r, cy + (y - ry) * r, cx + (x + rx) * r, cy + (y + ry) * r], fill=c)

    def poly(points, c, both=True):
        for s in ((-1, 1) if both else (1,)):
            d.polygon([(cx + s * x * r, cy + y * r) for x, y in points], fill=c)

    for s in (-1, 1):
        ell(s * .70, -.66, .25, .25, FUR)
        ell(s * .70, -.63, .13, .13, FUR_DARK)
    # the head: broad brow, heavy cheeks in tufts, a narrow jaw
    half = [(0, -.86), (.22, -.90), (.46, -.80), (.72, -.62), (.88, -.34), (.98, -.18), (.88, -.12), (1.04, .10), (.88, .12),
            (1.00, .38), (.82, .34), (.86, .62), (.66, .54), (.62, .82), (.44, .74), (.34, 1.00), (.16, .94), (0, 1.02)]
    d.polygon([(cx + x * r, cy + y * r) for x, y in half + [(-x, y) for x, y in half[::-1]]], fill=FUR)
    poly([(0, -.62), (.16, -.74), (.30, -.40), (.20, -.02), (0, .06)], FUR_LIGHT)            # forehead blaze
    poly([(.52, -.62), (.70, -.42), (.60, -.38)], FUR_LIGHT)
    poly([(.60, .06), (.84, .20), (.66, .26)], FUR_DARK)                                     # cheek shading
    poly([(.52, .36), (.70, .50), (.54, .54)], FUR_DARK)
    poly([(.13, -.02), (.62, -.36), (.70, -.12), (.44, .06), (.22, .08)], FUR_DARK)          # eye sockets, brows down
    poly([(.24, .00), (.56, -.17), (.52, -.03), (.36, .04)], EYE)
    poly([(0, .08), (.24, .12), (.40, .34), (.40, .60), (.24, .70), (0, .72)], FUR_LIGHT)    # muzzle
    poly([(0, .12), (.20, .12), (.17, .27), (.06, .35), (0, .35)], FUR_DARK)                 # nose
    poly([(0, .44), (.14, .47), (.33, .42), (.36, .62), (.22, .80), (0, .84)], CLOTH_DARK)   # open jaws
    poly([(.13, .46), (.27, .44), (.20, .66)], EYE)                                          # fangs
    poly([(.10, .81), (.20, .78), (.15, .64)], EYE)
    return im


def with_glow(im, radius, strength):
    a = im.getchannel('A').filter(ImageFilter.GaussianBlur(radius)).point(lambda v: min(255, int(v * strength)))
    glow = Image.new('RGBA', im.size, TRIM + (0,))
    glow.putalpha(a)
    glow.alpha_composite(im)
    return glow


def cloth(w, h, base, dark):
    """Woven cloth with soft vertical folds."""
    im = Image.new('RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            f = .5 + .32 * math.sin(x / w * 21 + .5 * math.sin(y / h * 5)) + .10 * math.sin(x / w * 57 + 1.3) - .25 * (y / h - .4)
            f = max(0, min(1, f + (.03 if (x // S + y // S) % 2 else -.03)))
            px[x, y] = tuple(int(dark[i] + (base[i] - dark[i]) * (.35 + .9 * f)) for i in range(3))
    return im


def curve(points, n=60):
    (x0, y0), (x1, y1), (x2, y2) = points
    return [((1 - t) ** 2 * x0 + 2 * t * (1 - t) * x1 + t * t * x2, (1 - t) ** 2 * y0 + 2 * t * (1 - t) * y1 + t * t * y2)
            for t in (i / n for i in range(n + 1))]


def tabard(stock):
    """256x192: the chest texture (128 high) over the waist texture (64). Left edge = middle of the front,
    right edge = middle of the back; the game mirrors both."""
    w, h = 256 * S, 192 * S
    outline = Image.new('L', (w, h), 255)
    a = stock.image('Item\\TextureComponents\\TorsoUpperTexture\\Tabard_A_01Silverwing_Chest_TU_M.blp').getchannel('A')
    outline.paste(a.resize((w, 128 * S), Image.LANCZOS), (0, 0))

    im = cloth(w, h, CLOTH, CLOTH_DARK).convert('RGBA')
    left = curve([(128 * S, -4 * S), (122 * S, 90 * S), (70 * S, 194 * S)])
    right = curve([(168 * S, -4 * S), (182 * S, 90 * S), (240 * S, 194 * S)])
    side = Image.new('L', (w, h), 0)
    ImageDraw.Draw(side).polygon(left + right[::-1], fill=255)
    im.paste(cloth(w, h, SIDE, CLOTH_DARK), (0, 0), side)

    d = ImageDraw.Draw(im)
    for line in (left, right):
        d.line(line, fill=CLOTH_DARK + (255,), width=13 * S, joint='curve')
        d.line(line, fill=TRIM + (255,), width=9 * S, joint='curve')
        d.line([(x - 1.5 * S, y) for x, y in line], fill=TRIM_LIGHT + (255,), width=2 * S, joint='curve')
    # neck and shoulder hem: a band along the stock outline
    solid = outline.point(lambda v: 255 if v > 127 else 0)
    for px, c in ((9, CLOTH_DARK), (7, TRIM), (2, TRIM_LIGHT)):
        inner = solid.filter(ImageFilter.MinFilter(3))
        for _ in range(px * S - 1):
            inner = inner.filter(ImageFilter.MinFilter(3))
        band = ImageChops.subtract(solid, inner)
        band.paste(0, (0, 100 * S, w, h))
        im.paste(Image.new('RGBA', (w, h), c + (255,)), (0, 0), band)

    for cx in (0, 256 * S):
        im.alpha_composite(with_glow(bear_head((w, h), cx, 122 * S, 42 * S), 5 * S, 1.1))
    im.putalpha(outline)
    im = im.resize((256, 192), Image.LANCZOS)
    return im.crop((0, 0, 256, 128)), im.crop((0, 128, 256, 192))


def icon():
    n = 64 * S
    im = Image.new('RGBA', (n, n), (10, 14, 24, 255))
    body = Image.new('L', (n, n), 0)
    d = ImageDraw.Draw(body)
    d.polygon([(int(x * S), int(y * S)) for x, y in
               ((14, 6), (24, 6), (32, 14), (40, 6), (50, 6), (54, 56), (43, 60), (32, 56), (21, 60), (10, 56))], fill=255)
    c = cloth(n, n, tuple(int(v * 1.5) for v in CLOTH), CLOTH_DARK).convert('RGBA')
    im.paste(c, (0, 0), body)
    inner = body
    for _ in range(3 * S):
        inner = inner.filter(ImageFilter.MinFilter(3))
    im.paste(Image.new('RGBA', (n, n), TRIM + (255,)), (0, 0), ImageChops.subtract(body, inner))
    im.alpha_composite(with_glow(bear_head((n, n), 32 * S, 35 * S, 15 * S), 2 * S, 1.1))
    return im.resize((64, 64), Image.LANCZOS)


def mount(stock):
    """The saddle bear, see-through like the stock Spectral Bear."""
    m2 = bytearray(stock.get(BEAR + '.m2'))
    if struct.unpack_from('<4sI', m2, 0) != (b'MD20', 264):
        raise SystemExit('unexpected bear model')
    pair = lambda o: struct.unpack_from('<II', m2, o)   # noqa: E731

    n, o = pair(0x50)                                   # textures: the fixed fur skin -> the spectral fur skin
    kind, _, length, name = struct.unpack_from('<IIII', m2, o)
    skin = (MOUNT_DIR + SKIN + '.blp').upper().encode() + b'\0'
    if kind or len(skin) > length or struct.unpack_from('<I', m2, o + 16)[0] != 12:
        raise SystemExit('unexpected bear textures')
    m2[name:name + length] = skin.ljust(length, b'\0')
    struct.pack_into('<I', m2, o + 8, len(skin))

    # materials: unlit and additive. Body, saddle and teeth write depth: the engine then lays the model's
    # depth down first and only the nearest surface glows. Without it every inner face shows as a shard.
    n, o = pair(0x70)
    for i, (flags, blend) in {0: (1, 4), 1: (1, 4), 3: (5, 4), 4: (17, 4), 8: (21, 4)}.items():
        struct.pack_into('<HH', m2, o + i * 4, flags, blend)

    skin00 = bytearray(stock.get(BEAR + '00.skin'))
    count, start = struct.unpack_from('<II', skin00, 4 + 8 * 4)
    keep = []
    for i in range(count):
        b = bytes(skin00[start + i * 24:start + i * 24 + 24])
        sub, layer = struct.unpack_from('<H', b, 4)[0], struct.unpack_from('<H', b, 12)[0]
        if sub not in (4, 5, 6) and not layer:          # no rider, no flag, no metal shine on a ghost
            keep.append(b)
    skin00[start:start + len(keep) * 24] = b''.join(keep)
    struct.pack_into('<I', skin00, 4 + 8 * 4, len(keep))

    anims = {}
    n, o = pair(0x1C)
    for i in range(n):
        a, v, _, _, flags = struct.unpack_from('<HHIfI', m2, o + i * 64)
        if not flags & 0x20:
            data = stock.get('%s%04d-%02d.anim' % (BEAR, a, v), need=False)
            if data:
                anims['%s%04d-%02d.anim' % (MOUNT, a, v)] = data

    s = stock.image('Creature\\NorthrendBearMount\\NorthrendBearMountSkinWhite2.blp')
    g = ImageOps.autocontrast(ImageOps.grayscale(s.convert('RGB')))
    tint = ImageOps.colorize(g, (0, 6, 12), (170, 236, 248), mid=(18, 74, 104))
    tint.putalpha(s.getchannel('A'))

    # the stock ghost skin fades to nothing from the shoulders back; carry the whole body, keep the veins
    f = stock.image('Creature\\Bear\\BearSkinSpectral.blp')
    fur = f.convert('RGB').point([min(255, int(255 * (v / 255) ** .72 * 1.1)) for v in range(256)] * 3)
    fur.putalpha(f.getchannel('A').point(lambda v: v if v < 16 else int(125 + v * 130 / 255)))
    return bytes(m2), bytes(skin00), anims, tint, fur


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--client', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--preview')
    a = ap.parse_args()
    stock = Stock(a.client)

    chest, waist = tabard(stock)
    write(a.out, 'Item\\TextureComponents\\TorsoUpperTexture\\%sTU_U.blp' % TABARD, blp.write_palettized(chest))
    write(a.out, 'Item\\TextureComponents\\TorsoLowerTexture\\%sTL_U.blp' % TABARD, blp.write_palettized(waist))
    ic = icon()
    write(a.out, 'Interface\\Icons\\%s.blp' % ICON, blp.write_dxt(ic, blp.DXT1) if hasattr(blp, 'DXT1') else blp.write_dxt(ic))

    m2, skin00, anims, saddle, fur = mount(stock)
    write(a.out, MOUNT + '.m2', m2)
    write(a.out, MOUNT + '00.skin', skin00)
    for n, d in sorted(anims.items()):
        write(a.out, n, d)
    write(a.out, MOUNT_DIR + SADDLE + '.blp', blp.write_dxt(saddle))
    write(a.out, MOUNT_DIR + SKIN + '.blp', blp.write_dxt(fur))

    if a.preview:
        p = Image.new('RGB', (1060, 640), (90, 90, 96))
        whole = Image.new('RGBA', (256, 192))
        whole.paste(chest, (0, 0))
        whole.paste(waist, (0, 128))
        front = Image.new('RGBA', (512, 192))
        front.paste(ImageOps.mirror(whole), (0, 0))
        front.paste(whole, (256, 0))
        big = front.resize((1024, 384), Image.LANCZOS)
        p.paste(big, (10, 10), big)
        b = ic.resize((192, 192), Image.LANCZOS)
        p.paste(b, (10, 420), b)
        p.paste(saddle.convert('RGB').resize((200, 200)), (230, 420))
        ghost = Image.new('RGBA', fur.size, (30, 30, 34, 255))
        ghost.alpha_composite(fur)
        p.paste(ghost.convert('RGB').resize((200, 200)), (450, 420))
        p.save(a.preview)


if __name__ == '__main__':
    main()
