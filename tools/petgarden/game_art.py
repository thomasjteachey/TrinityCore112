"""The pictures of the Pet Garden's small games (CENTURION_PetGardenGames.lua), drawn here: Interface\\PetGarden\\*.blp, for patch-W.

  python game_art.py <out: client files' folder>      and <out>/game_art.png, all of them side by side"""
import math, os, struct, sys
from PIL import Image, ImageDraw, ImageFilter

S, K = 64, 8                                                                       # size, and how much finer they are drawn
INK = (43, 30, 22, 255)


def blp(im):
    """BLP2, plain BGRA with all mip levels"""
    w, h = im.size; offsets, sizes, data = [], [], b''; at = 148 + 1024; m = im.convert('RGBA')
    while True:
        r, g, b, a = m.split(); d = Image.merge('RGBA', (b, g, r, a)).tobytes(); offsets.append(at + len(data)); sizes.append(len(d)); data += d
        if m.size == (1, 1): break
        m = m.resize((max(1, m.size[0] // 2), max(1, m.size[1] // 2)), Image.LANCZOS)
    pad = lambda v: v + [0] * (16 - len(v))
    return b'BLP2' + struct.pack('<IBBBBII', 1, 3, 8, 8, 1, w, h) + struct.pack('<16I', *pad(offsets)) + struct.pack('<16I', *pad(sizes)) + bytes(1024) + data


def sheet(): im = Image.new('RGBA', (S * K, S * K)); return im, ImageDraw.Draw(im)
def P(*v): return [c * K for c in v]
def done(im): return im.resize((S, S), Image.LANCZOS)


def ball(color, dark):
    im, d = sheet(); d.ellipse(P(5, 5, 59, 59), fill=INK); body = Image.new('RGBA', im.size)
    for i in range(40):                                                            # light from the upper left
        t = i / 39; r = 25 * (1 - t); cx, cy = 32 - 8 * t, 32 - 9 * t; c = tuple(int(a + (b - a) * t) for a, b in zip(dark, color)) + (255,)
        ImageDraw.Draw(body).ellipse(P(cx - r, cy - r, cx + r, cy + r), fill=c)
    im.alpha_composite(body); shine = Image.new('RGBA', im.size); ImageDraw.Draw(shine).ellipse(P(17, 13, 31, 23), fill=(255, 255, 255, 190))
    im.alpha_composite(shine.filter(ImageFilter.GaussianBlur(1.5 * K))); return im


def paw(d, x, y, s, fill):
    d.ellipse(P(x - 9 * s, y - 2 * s, x + 9 * s, y + 13 * s), fill=fill)
    for a, b in ((-12, -5), (-4.5, -12), (4.5, -12), (12, -5)): d.ellipse(P(x + (a - 4) * s, y + (b - 5) * s, x + (a + 4) * s, y + (b + 5) * s), fill=fill)


def coin():
    im, d = sheet(); d.ellipse(P(5, 5, 59, 59), fill=INK); d.ellipse(P(7, 7, 57, 57), fill=(214, 146, 26, 255)); d.ellipse(P(7, 6, 56, 54), fill=(255, 205, 66, 255))
    d.ellipse(P(12, 12, 52, 52), fill=(226, 160, 34, 255)); d.ellipse(P(13, 13, 52, 51), fill=(255, 218, 94, 255)); paw(d, 32, 33, 1.05, (196, 126, 20, 255)); return im


def card(face):
    im, d = sheet(); d.rounded_rectangle(P(2, 2, 62, 62), 9 * K, fill=INK); d.rounded_rectangle(P(4, 4, 60, 60), 7 * K, fill=face); return im, d


def back():
    im, d = card((72, 122, 82, 255)); d.rounded_rectangle(P(8, 8, 56, 56), 5 * K, outline=(140, 190, 120, 255), width=2 * K); paw(d, 32, 32, 1.2, (170, 215, 140, 255)); return im


PAPER = (240, 229, 200, 255)


def rock():
    im, d = card(PAPER); out = [(12, 42), (15, 26), (26, 16), (41, 17), (52, 29), (52, 44), (42, 50), (19, 50)]
    d.polygon([(x * K, y * K) for x, y in out], fill=(128, 128, 136, 255)); d.polygon([(x * K, y * K) for x, y in [(15, 26), (26, 16), (41, 17), (34, 28), (20, 32)]], fill=(178, 178, 186, 255))
    d.polygon([(x * K, y * K) for x, y in [(34, 28), (41, 17), (52, 29), (52, 44), (40, 40)]], fill=(98, 98, 108, 255)); d.line([(x * K, y * K) for x, y in out + out[:2]], fill=INK, width=int(2.2 * K), joint='curve'); return im


def paper():
    im, d = card(PAPER); s = Image.new('RGBA', im.size); e = ImageDraw.Draw(s); e.polygon([(x * K, y * K) for x, y in [(18, 12), (40, 12), (48, 20), (48, 53), (18, 53)]], fill=(255, 255, 255, 255))
    e.line([(x * K, y * K) for x, y in [(18, 12), (40, 12), (48, 20), (48, 53), (18, 53), (18, 12), (40, 12)]], fill=INK, width=2 * K, joint='curve'); e.polygon([(x * K, y * K) for x, y in [(40, 12), (48, 20), (40, 20)]], fill=(205, 215, 225, 255), outline=INK)
    for k, y in enumerate((27, 33, 39, 45)): e.line(P(23, y, 43 if k < 3 else 35, y), fill=(120, 140, 170, 255), width=int(1.8 * K))
    im.alpha_composite(s.rotate(-8, Image.BICUBIC, center=(32 * K, 32 * K))); return im


def scissors():
    im, d = card(PAPER); F = 1.3                                                  # F: bigger, to fill the card
    for sign in (-1, 1):
        a = math.radians(17 * sign); turn = lambda x, y: ((32 + (x * math.cos(a) - y * math.sin(a)) * F) * K, (33.5 + (x * math.sin(a) + y * math.cos(a)) * F) * K)
        d.polygon([turn(-3 * sign, 3), turn(2.5 * sign, 3), turn(1.6 * sign, -16), turn(-.4 * sign, -23)], fill=(188, 198, 208, 255), outline=INK, width=int(1.4 * K))
        d.line([turn(0, 2), turn(0, 9)], fill=(196, 58, 46, 255), width=int(4.5 * K)); x, y = turn(-1.5 * sign, 15); r = 6.2 * F * K
        d.ellipse((x - r, y - r, x + r, y + r), outline=INK, width=int(4.6 * K)); r -= .9 * K; d.ellipse((x - r, y - r, x + r, y + r), outline=(214, 70, 54, 255), width=int(2.9 * K))
    d.ellipse(P(30, 32, 34, 36), fill=INK); return im


ART = {'BallRed': lambda: ball((255, 96, 74), (150, 22, 16)), 'BallGreen': lambda: ball((128, 232, 92), (24, 110, 28)), 'Coin': coin, 'CardBack': back, 'Rock': rock, 'Paper': paper, 'Scissors': scissors}

if __name__ == '__main__':
    out = os.path.join(sys.argv[1], 'Interface', 'PetGarden'); os.makedirs(out, exist_ok=True); show = Image.new('RGBA', (S * 2 * len(ART), S * 2), (40, 60, 45, 255))
    for k, (name, draw) in enumerate(ART.items()):
        im = done(draw()); open(os.path.join(out, name + '.blp'), 'wb').write(blp(im)); show.alpha_composite(im.resize((S * 2, S * 2), Image.LANCZOS), (S * 2 * k, 0))
    show.convert('RGB').save(os.path.join(sys.argv[1], '..', 'game_art.png')); print('%d pictures' % len(ART))
