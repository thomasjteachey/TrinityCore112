"""The art of the War for Tanaris' console (Mados: CENTURION_TanarisWar.lua), drawn from scratch: a relief is built from distances and noise
and then lit, so stone, gold and iron all catch the same light.

    python build_war_console_art.py <out folder>

Writes Interface/Centurion/TanarisWar/*.tga for patch-R, and sheet.png beside the folder to look at. Block<A|H> is the frame round the map
and round the buttons, Strip<A|H> the ledge behind the action bar, Top<A|H> the bar with the supplies; A Alliance, H Horde. Sizes in the
interface's own units are given where each is drawn and must match the Lua file.
"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from build_worldmap_art import zone_sheet, VIS_W, VIS_H
import chain

K = 4                                                            # drawn at 4 pixels a unit
rng = np.random.default_rng(1620)
WAR = (-7040.0, -9520.0, -2210.0, -4690.0)                       # the square map: world X top, bottom, world Y left, right


def smooth(e0, e1, x): t = np.clip((x - e0) / (e1 - e0), 0, 1); return t * t * (3 - 2 * t)


def blur(a, r):
    if r <= 0: return a
    n = int(3 * r) | 1; k = np.exp(-0.5 * ((np.arange(n) - n // 2) / r) ** 2); k /= k.sum()
    pad = np.pad(a, n // 2, mode='edge')
    f = lambda v: np.convolve(v, k, 'valid')
    return np.apply_along_axis(f, 1, np.apply_along_axis(f, 0, pad))


def noise(h, w, cells):
    out = np.zeros((h, w))
    for c, amp in cells:
        g = rng.random((h // c + 3, w // c + 3)).astype(np.float32)
        out += amp * np.asarray(Image.fromarray(g).resize(((w // c + 3) * c, (h // c + 3) * c), Image.BICUBIC))[:h, :w]
    return out


def grid(w, h): return np.meshgrid((np.arange(w * K) + .5) / K, (np.arange(h * K) + .5) / K)


def box(x, y, x0, y0, x1, y1, r=0):
    """Signed distance to a rounded box, negative inside."""
    qx = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r; qy = np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r


def tri(x, y, cx, base, half, tip):
    """Signed distance (roughly) to a spike standing on y = base, its point at y = tip."""
    s = half / (base - tip); return np.maximum((np.abs(x - cx) - (y - tip) * s) / np.hypot(1, s), y - base)


GOLD, IRON, STEEL = (np.array(c) / 255 for c in ((232, 178, 74), (104, 92, 84), (172, 170, 172)))
STONE = {'A': np.array((132, 132, 140)) / 255, 'H': np.array((92, 62, 44)) / 255}
GEM = {'A': np.array((44, 108, 226)) / 255, 'H': np.array((214, 34, 22)) / 255}


class Relief:
    def __init__(s, w, h):
        s.x, s.y = grid(w, h); s.h = np.zeros_like(s.x); s.c = np.zeros(s.x.shape + (3,)); s.a = np.zeros_like(s.x); s.g = np.zeros_like(s.x)

    def put(s, d, height, colour, gloss, soft=.25):
        """Lay a shape (inside where d < 0) on top."""
        m = 1 - smooth(-soft, soft, d); s.h = s.h * (1 - m) + height * m; s.c = s.c * (1 - m[..., None]) + colour * m[..., None]
        s.g = s.g * (1 - m) + gloss * m; s.a = np.maximum(s.a, m)

    def band(s, d, at, width, up, colour, gloss=.8, base=0):
        """A round moulding along the line d = at."""
        t = np.clip(np.abs(d - at) / (width / 2), 0, 1); s.put(np.abs(d - at) - width / 2, base + up * np.sqrt(1 - t * t), colour, gloss)

    def dome(s, cx, cy, r, up, colour, gloss, base=0):
        q = np.hypot(s.x - cx, s.y - cy); s.put(q - r, base + up * np.sqrt(np.clip(1 - (q / r) ** 2, 0, 1)), colour, gloss)

    def gem(s, cx, cy, r, side, base=0):
        s.dome(cx, cy, r + 1.8, 2.2, GOLD if side == 'A' else STEEL, .8, base); s.dome(cx, cy, r, 2.6, GEM[side], 1.6, base + 1)

    def lit(s, amb=.42):
        h = blur(s.h, .22 * K); gy, gx = np.gradient(h * K); n = np.stack((-gx, -gy, np.full_like(gx, 1.15)), -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)
        l = np.array((-.48, -.72, .62)); l /= np.linalg.norm(l); half = l + np.array((0, 0, 1)); half /= np.linalg.norm(half)
        dif = np.clip(n @ l, 0, 1); spec = np.clip(n @ half, 0, 1) ** 26 * s.g; ao = np.clip(1 - .10 * (blur(s.h, 2.2 * K) - h), .45, 1.12)
        rgb = s.c * (amb + 1.0 * dif)[..., None] * ao[..., None] + (spec * .55)[..., None] * (s.c * .5 + .5)
        return np.concatenate((np.clip(rgb, 0, 1), s.a[..., None]), -1)


def stonework(r, side, d):
    """Courses of blocks for the Alliance, riveted dark plates for the Horde."""
    h, w = r.x.shape; grain = noise(h, w, ((3, .35), (8, .6), (24, .9))); tone = noise(h, w, ((40, .5), (110, .7)))
    course, long = (11, 27) if side == 'A' else (23, 31)
    row = np.floor(r.y / course); u = r.x / long + (row % 2) * .5; e = np.minimum(np.minimum(r.y % course, course - r.y % course), np.minimum(u % 1, 1 - u % 1) * long)
    shade = np.sin(row * 12.9898 + np.floor(u) * 78.233) * 43758.5453; shade -= np.floor(shade)
    col = STONE[side] * (.72 + .28 * shade + .30 * (tone - .6))[..., None]
    r.put(d, 3 + 1.5 * smooth(.2, 1.7, e) + .55 * grain * (1 if side == 'A' else .55), col, .10 if side == 'A' else .35)
    if side == 'H':
        rx, ry = (u % 1 - .5) * long, r.y % course - course / 2
        for a in (-1, 1):
            for b in (-1, 1):
                q = np.hypot(rx - a * (long / 2 - 4), ry - b * (course / 2 - 4)); r.put(np.maximum(q - 1.5, d), 4.6 + 1.6 * np.sqrt(np.clip(1 - (q / 1.5) ** 2, 0, 1)), IRON * 1.15, .6)


BW, BH, HOLE = 236, 264, (20, 48, 216, 244)                      # a block: width, height, and the opening x0 y0 x1 y1


def block(side):
    r = Relief(BW, BH); x, y = r.x, r.y; body = box(x, y, 1, 29, BW - 1, BH + 30, 7); trim = GOLD if side == 'A' else IRON
    if side == 'A':                                              # battlements, and a pointed gable in the middle
        for cx in (17, 45, 73, 163, 191, 219): stonework(r, side, box(x, y, cx - 9, 15, cx + 9, 44, 1.5)); r.band(np.where(y < 24, box(x, y, cx - 9, 15, cx + 9, 60, 1.5), 9), -1.2, 2.4, 2.4, GOLD, .9, 4)
        g = np.maximum(tri(x, y, 118, 48, 42, 0), body * 0 - 1); stonework(r, side, g); r.band(g, -2, 3.4, 3, GOLD, .9, 4)
    else:                                                        # iron spikes, tall by the middle
        for cx, half, tip in ((14, 8, 6), (38, 7, 14), (60, 7, 14), (82, 8, 7), (154, 8, 7), (176, 7, 14), (198, 7, 14), (222, 8, 6), (118, 24, 0)):
            t = tri(x, y, cx, 40, half, tip); r.put(t, 2 + np.clip(-t, 0, 7) * 1.1, STEEL * (.62 + .25 * noise(*x.shape, ((6, .6), (30, .8))))[..., None], .9)
    stonework(r, side, body)
    r.band(body, -2.6, 4.4, 3.6, trim, .9, 3.5)
    o = box(x, y, *HOLE, 1); r.band(o, 3.2, 5.2, 3.8, trim, .9, 3.2); r.band(o, 7.0, 1.8, 1.4, trim * .8, .6, 3.6)
    for cx in (11, BW - 11):
        for cy in (40, BH - 12): r.gem(cx, cy, 4.6, side, 4)
    r.gem(118, 29, 7.5, side, 4)
    r.put(o, -3, np.array((.02, .02, .025)), 0)                  # the opening: dark, and shaded at its edge by the moulding
    img = r.lit(); inside = 1 - smooth(-.2, .2, o); img[..., :3] *= (1 - inside * .8)[..., None]; return img


SW, SH = 128, 72                                                 # a piece of the ledge; repeats sideways


def strip(side):
    r = Relief(SW, SH); d = 4 - r.y; stonework(r, side, d); trim = GOLD if side == 'A' else IRON
    r.band(d, -2.4, 4.4, 3.4, trim, .9, 3.5); r.band(d, -8, 1.8, 1.4, trim * .8, .6, 3.8)
    img = r.lit(); e = np.clip(np.minimum(r.x, SW - r.x) / 14, 0, 1)[..., None]   # both ends fade into one tone, so pieces meet
    img[..., :3] = img[..., :3] * e + img[..., :3].mean(1, keepdims=True) * (1 - e); return img


TW, TH = 500, 40                                                 # the bar at the top: four sunk fields
FIELDS = ((14, 134), (142, 246), (254, 358), (366, 486))


def top(side):
    r = Relief(TW, TH); x, y = r.x, r.y; body = np.maximum(box(x, y, 2, -20, TW - 2, 36, 9), -1e9); trim = GOLD if side == 'A' else IRON
    stonework(r, side, body); r.band(body, -2.2, 4, 3.4, trim, .9, 3.5)
    if side == 'H':
        for cx in range(30, TW - 20, 40):
            t = -tri(x, -y, cx, -33, 5, -40); t = np.maximum(np.abs(x - cx) - (40 - y) * .7, 33 - y); r.put(t, 3 + np.clip(-t, 0, 4), STEEL * .8, .9)
    sunk = np.zeros_like(x)
    for a, b in FIELDS:
        f = box(x, y, a, 6, b, 27, 3); r.band(f, 1.5, 2.6, 2, trim, .8, 3.6); r.put(f, -2, np.array((.05, .05, .06)), 0); sunk = np.maximum(sunk, 1 - smooth(-.2, .2, f))
    img = r.lit(); img[..., :3] *= (1 - sunk * .5)[..., None]; return img


def square(fn, n=64): r = Relief(n, n); return fn(r, r.x, r.y)


def slot(r, x, y):                                               # an empty button socket
    d = box(x, y, 3, 3, 61, 61, 5); r.put(d, 1.5, np.array((.16, .15, .15)), .2); r.band(d, -1.6, 3, 1.6, IRON * 1.1, .6, 1.5)
    f = box(x, y, 8, 8, 56, 56, 3); r.put(f, -2.5, np.array((.07, .07, .08)), 0); return r.lit()


def rim(r, x, y):                                                # what lies over a button's icon
    d = box(x, y, 1, 1, 63, 63, 6); r.put(d, 1.5, GOLD * .55, .4); r.band(d, -3.2, 5.6, 3, GOLD, .9, 1.5)
    img = r.lit(); hole = 1 - smooth(-.3, .3, box(x, y, 7.5, 7.5, 56.5, 56.5, 3)); img[..., 3] *= 1 - hole; return img


def glow(r, x, y):                                               # added over a lit button
    d = box(x, y, 5, 5, 59, 59, 5); a = np.exp(-(d / 3.2) ** 2); img = np.ones(x.shape + (4,)); img[..., 3] = a; return img


def pin(kind):
    """64 units, to be tinted: white shapes with a dark edge."""
    S = 8; im = Image.new('RGBA', (64 * S, 64 * S)); d = ImageDraw.Draw(im); w, k = (255, 255, 255, 255), (18, 12, 6, 255); P = lambda pts: [(a * S, b * S) for a, b in pts]
    if kind == 'well':
        d.ellipse((4 * S, 4 * S, 60 * S, 60 * S), fill=k); d.ellipse((9 * S, 9 * S, 55 * S, 55 * S), fill=w)
        d.line(P(((19, 49), (32, 13), (45, 49))), fill=k, width=5 * S, joint='curve')
        for q in (.45, .78): d.line(P(((32 - 13 * q, 13 + 36 * q), (32 + 13 * q, 13 + 36 * q))), fill=k, width=5 * S)
    elif kind == 'core':
        keep = ((6, 60), (6, 6), (20, 6), (20, 16), (25, 16), (25, 6), (39, 6), (39, 16), (44, 16), (44, 6), (58, 6), (58, 60)); d.polygon(P(keep), fill=k)
        keep = ((11, 55), (11, 11), (15, 11), (15, 21), (30, 21), (30, 11), (34, 11), (34, 21), (49, 21), (49, 11), (53, 11), (53, 55)); d.polygon(P(keep), fill=w)
        d.pieslice((24 * S, 32 * S, 40 * S, 48 * S), 180, 360, fill=k); d.rectangle((24 * S, 40 * S, 40 * S, 55 * S), fill=k)
    elif kind == 'shop':
        d.polygon(P(((2, 34), (32, 4), (62, 34), (54, 34), (54, 60), (10, 60), (10, 34))), fill=k); d.polygon(P(((13, 32), (32, 12), (51, 32), (49, 32), (49, 55), (15, 55), (15, 32))), fill=w)
        d.rectangle((25 * S, 38 * S, 39 * S, 55 * S), fill=k)
    elif kind == 'gun': d.polygon(P(((32, 6), (58, 32), (32, 58), (6, 32))), fill=k); d.polygon(P(((32, 15), (49, 32), (32, 49), (15, 32))), fill=w)
    elif kind == 'dot': d.ellipse((10 * S, 10 * S, 54 * S, 54 * S), fill=k); d.ellipse((18 * S, 18 * S, 46 * S, 46 * S), fill=w)
    elif kind == 'mine':                                         # a miner's pick
        for ink, more in ((k, 5), (w, 0)):
            d.line(P(((14 - more * .5, 56 + more * .6), (40, 22))), fill=ink, width=(6 + more * 2) * S)
            d.polygon(P(((6 - more, 17 + more), (24, 8 - more), (42, 10 - more), (55 + more * .6, 23 - more * .6), (59 + more * .6, 42 + more * 1.4), (47 - more * .4, 28 + more * .7), (35, 20 + more), (22, 17 + more))), fill=ink)
    elif kind == 'ring':
        d.ellipse((3 * S, 3 * S, 61 * S, 61 * S), outline=w, width=6 * S)
    return im


def field():
    """The battlefield without the marks: those are drawn live."""
    c = chain.Chain(); zl, zr, zt, zb = -218.75, -7118.75, -5875.0, -10475.0; px = lambda wy: (zl - wy) / (zl - zr) * VIS_W; py = lambda wx: (zt - wx) / (zt - zb) * VIS_H
    return zone_sheet(c).resize((512, 512), Image.LANCZOS, box=(px(WAR[2]), py(WAR[0]), px(WAR[3]), py(WAR[1]))).filter(ImageFilter.UnsharpMask(1.6, 60, 2))


def main(out):
    d = os.path.join(out, 'Interface', 'Centurion', 'TanarisWar'); os.makedirs(d, exist_ok=True); made = {}

    def save(name, img, size):
        if isinstance(img, np.ndarray):                          # weigh colour by cover when shrinking, or edges go dark
            a = img[..., 3:]; p = np.concatenate((img[..., :3] * a, a), -1); s = np.stack([np.asarray(Image.fromarray(p[..., i].astype(np.float32)).resize(size, Image.BOX if size[0] < p.shape[1] else Image.BICUBIC)) for i in range(4)], -1)
            s[..., :3] /= np.maximum(s[..., 3:], 1e-3); img = Image.fromarray((np.clip(s, 0, 1) * 255 + .5).astype(np.uint8), 'RGBA')
        else: img = img.convert('RGBA').resize(size, Image.LANCZOS) if img.size != size else img.convert('RGBA')
        img.save(os.path.join(d, name + '.tga'), compression=None); made[name] = img
    for side in 'AH': save('Block' + side, block(side), (512, 512)); save('Strip' + side, strip(side), (256, 128)); save('Top' + side, top(side), (1024, 64))
    save('Slot', square(slot), (128, 128)); save('Rim', square(rim), (128, 128)); save('Glow', square(glow), (128, 128))
    atlas = Image.new('RGBA', (512, 64))
    for i, k in enumerate(('core', 'well', 'shop', 'gun', 'dot', 'ring', 'mine')): atlas.paste(pin(k).resize((64, 64), Image.LANCZOS), (i * 64, 0))
    save('Pins', atlas, (512, 64)); f = field(); f.putalpha(255); save('Field', f, (512, 512))
    s = Image.new('RGBA', (1560, 900), (64, 84, 70, 255))
    for i, side in enumerate('AH'):
        ox = i * 780
        for n, w, h, x, y in (('Strip', 128, 72, 236, 640), ('Strip', 128, 72, 364, 640), ('Block', 236, 264, 0, 448), ('Block', 236, 264, 500, 448), ('Top', 500, 40, 120, 0)):
            s.alpha_composite(made[n + side].resize((w, h), Image.LANCZOS), (ox + x, y))
        s.alpha_composite(made['Field'].resize((196, 196), Image.LANCZOS), (ox + 20, 496))
    for i, n in enumerate(('Slot', 'Rim', 'Glow')): s.alpha_composite(made[n], (20 + i * 150, 180))
    s.alpha_composite(atlas, (500, 200)); s.convert('RGB').save(os.path.join(os.path.dirname(out.rstrip('/\\')), 'sheet.png'))


if __name__ == '__main__': main(sys.argv[1])
