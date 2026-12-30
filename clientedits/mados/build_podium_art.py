#!/usr/bin/env python3
"""Draw the art of Mados's victory podium, the panel beside the final scoreboard.

Everything here is drawn by this script: no pixels come from another game's files. It writes

  <out>/Steps.tga   the three stone steps for the 2nd, the 1st and the 3rd place, each with a dark plate for a name
  <out>/Light.tga   the light behind the winners, white so that the panel can give it the side's colour

usage: build_podium_art.py <out dir> [preview.png]

<out dir> mirrors the MPQ path: ...\\Interface\\Centurion\\Podium. The TGAs go into the Mados patch-R there.
The sizes below are the ones Gameplay/Realm/Modules/CenturionVictoryPodium.lua lays out.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

from build_click_cast_art import S, Art, box, write_tga

WIDTH, HEIGHT = 366, 162        # the steps, in UI units
STEP = 122                      # one step's width
TOPS = (38, 20, 56)             # 2nd, 1st, 3rd, from the left: where each step's front face begins
DEPTH = 15                      # how much of a step's top the camera sees above that
LIP = 9                         # the slab that overhangs the face
STONE = np.array((0.36, 0.355, 0.37))
GOLD_LIGHT = np.array((0.95, 0.78, 0.42))
GOLD_DARK = np.array((0.42, 0.29, 0.10))


def noise(shape, scale, seed):
    """Smooth noise between -1 and 1 with features of about scale pixels."""
    rng = np.random.default_rng(seed)
    small = rng.random((shape[0] // scale + 3, shape[1] // scale + 3))
    im = Image.fromarray((small * 255).astype(np.uint8)).resize(
        ((shape[1] // scale + 3) * scale, (shape[0] // scale + 3) * scale), Image.BICUBIC)
    return np.asarray(im, dtype=float)[:shape[0], :shape[1]] / 127.5 - 1


def soft(d, width=0.5):
    """Coverage of a signed distance, anti-aliased over width UI units."""
    return np.clip(0.5 - d / width, 0, 1)


def steps():
    art = Art(WIDTH, HEIGHT)
    grain = 0.045 * noise(art.a.shape, 3, 1) + 0.05 * noise(art.a.shape, 14, 2) + 0.05 * noise(art.a.shape, 60, 3)
    veins = np.clip(1 - np.abs(noise(art.a.shape, 34, 4) + 0.35 * noise(art.a.shape, 9, 5)) * 16, 0, 1) * 0.05

    def stone(level):
        return np.clip(STONE * (np.asarray(level) + grain - veins)[..., None], 0, 1)

    # the sides first: the middle step stands in front of them
    for index in (0, 2, 1):
        x0, x1 = index * STEP, (index + 1) * STEP
        if index == 1:
            x0, x1 = x0 - 3, x1 + 3
        top = TOPS[index]
        middle = (x0 + x1) / 2
        # the top, seen from slightly above: narrower at the back
        t = np.clip((art.y - (top - DEPTH)) / DEPTH, 0, 1)
        half = (x1 - x0) / 2 - 11 * (1 - t)
        surface = np.maximum(np.abs(art.x - middle) - half, np.abs(art.y - (top - DEPTH / 2)) - DEPTH / 2)
        art.paint(soft(surface), stone(0.95 + 0.45 * t))
        # where the winner stands
        shadow = np.hypot((art.x - middle) / 34, (art.y - (top - DEPTH * 0.45)) / 5.5)
        art.paint(np.clip(1.15 - shadow, 0, 1) * soft(surface), (0.03, 0.03, 0.04), 0.6)
        # the front face, darker towards the floor
        face = box(art, x0 + 3, top + LIP - 1, x1 - 3, HEIGHT)
        fall = np.clip((art.y - top) / (HEIGHT - top), 0, 1)
        edge = np.clip(1 - np.minimum(art.x - x0 - 3, x1 - 3 - art.x) / 7, 0, 1)
        art.paint(soft(face), stone(0.72 - 0.38 * fall - 0.22 * edge))
        # the slab's lip with a gold line along it, and its shadow on the face
        art.paint(soft(face) * np.clip(1 - (art.y - top - LIP) / 6, 0, 1) * (art.y > top + LIP), (0, 0, 0), 0.55)
        lip = box(art, x0, top, x1, top + LIP, 1.5)
        art.paint(soft(lip), stone(1.18 - 0.06 * (art.y - top)))
        art.paint(soft(np.maximum(lip, np.abs(art.y - top - 0.6) - 0.6)), (0.80, 0.79, 0.80), 0.55)
        glint = 0.5 + 0.5 * np.cos((art.x - middle) / (x1 - x0) * 5.0)
        gold = GOLD_DARK + (GOLD_LIGHT - GOLD_DARK) * glint[..., None]
        art.paint(soft(np.abs(art.y - top - LIP + 2.4) - 1.0) * soft(lip), gold)
        # the plate the name is written on
        plate = box(art, x0 + 9, top + LIP + 6, x1 - 9, HEIGHT - 8, 3)
        art.paint(soft(plate), (0.035, 0.035, 0.045), 0.82)
        art.paint(soft(np.abs(plate) - 0.5), gold * 0.75, 0.9)
        art.paint(soft(np.abs(plate + 2) - 0.3), (0, 0, 0), 0.5)
    # the floor they stand on
    art.paint(soft(np.abs(art.y - HEIGHT + 2) - 2.5), stone(0.35))
    return art.image()


def light(width=366, height=404):
    """Beams that fan out from behind the middle step, and a glow over it."""
    ys, xs = np.mgrid[0:height, 0:width].astype(float)
    dx, dy = (xs - width / 2) / (width / 2), (height - 142 - ys) / height
    angle = np.degrees(np.arctan2(dx * width / 2 / height, dy + 0.18))
    beams = np.zeros_like(xs)
    for centre, spread, power in ((0, 7, 1.0), (-17, 5, 0.75), (17, 5, 0.75), (-33, 6, 0.55), (33, 6, 0.55), (-52, 7, 0.35), (52, 7, 0.35)):
        beams += power * np.exp(-((angle - centre) / spread) ** 2)
    distance = np.hypot(dx * 0.75, dy)
    glow = np.exp(-(distance / 0.42) ** 2)
    alpha = (0.42 * beams * np.exp(-distance / 0.75) + 0.62 * glow) * np.clip((dy + 0.32) / 0.2, 0, 1)
    # nothing at the panel's own edges
    edge = np.minimum(np.minimum(xs, width - 1 - xs) / 40, np.minimum(ys, height - 1 - ys) / 50)
    alpha *= np.clip(edge, 0, 1)
    alpha += 0.012 * np.random.default_rng(7).standard_normal(alpha.shape) * (alpha > 0.02)
    im = np.dstack([np.full((height, width, 3), 255.0), np.clip(alpha, 0, 1)[..., None] * 255])
    return Image.fromarray(im.astype(np.uint8), 'RGBA').filter(ImageFilter.GaussianBlur(0.8))


def sheet(im, size):
    """The picture in the top left of a power-of-two texture, its last row and column stretched past the edge."""
    out = Image.new('RGBA', size, (0, 0, 0, 0))
    out.paste(im, (0, 0))
    return out


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    front, back = steps(), light()
    write_tga(sheet(front, (1024, 512)), os.path.join(out, 'Steps.tga'))
    write_tga(sheet(back, (512, 512)), os.path.join(out, 'Light.tga'))
    if len(sys.argv) > 2:
        panel = Image.new('RGBA', (back.width * S, back.height * S), (0, 0, 0, 255))
        tint = Image.merge('RGBA', [back.getchannel('A').point(lambda v, k=k: 255) for k in range(3)] + [back.getchannel('A')])
        tint = Image.fromarray((np.asarray(tint) * np.array((0.25, 0.5, 1.0, 1.0))).astype(np.uint8), 'RGBA')
        panel.alpha_composite(tint.resize(panel.size))
        panel.alpha_composite(front, (0, panel.height - front.height))
        panel.convert('RGB').save(sys.argv[2])


if __name__ == '__main__':
    main()
