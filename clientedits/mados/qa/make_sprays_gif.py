#!/usr/bin/env python3
"""The GIF of the sprays: bursts of screenshots from one or more runs of sprays.lua, one after the other.

usage: make_sprays_gif.py <out.gif> <run folder>:<burst name>[:<caption>] ...

A burst's name is what the log calls it ("burst wall from shot 1" is "wall"); "wall@1.5" is its first 1.5 seconds,
"wall@-2" its last 2. "#149@0.25,0.4" is screenshot 149 as a still: the half of the screen from there on.
"""
import glob
import os
import re
import sys

import numpy
from PIL import Image, ImageDraw, ImageFont

WIDTH, FPS, SHOT_FPS = 448, 10, 12
CROP = (0.15, 0.08, 0.85, 0.78)     # the middle of the screen, where the paint is
STILL = 14                          # a pixel that changes by less than this stays as it was: a smaller file


def frames(run, name):
    log = open(os.path.join(run, 'MadosSelfTestLog.lua'), encoding='utf-8', errors='replace').read()
    start = list(re.finditer(r'burst %s from shot (\d+)' % re.escape(name), log))[-1]     # the log goes on from run to run
    end = re.search(r'burst ends at shot (\d+)|SPR shot (\d+)|burst .* from shot (\d+)', log[start.end():])
    last = int(end.group(1)) if end.group(1) else int(end.group(2) or end.group(3)) - 1
    shots = {int(os.path.basename(p).split('.')[0]): p for p in glob.glob(os.path.join(run, '*.tga'))}
    first = int(start.group(1))
    count = int((last - first + 1) * FPS / SHOT_FPS)
    return [shots[n] for n in (first + i * SHOT_FPS // FPS for i in range(count)) if n in shots]


def colours(pictures):
    """One palette for a scene, or the picture shimmers. Half of it is for the vivid pixels: the paint is small, and
    a palette by count alone leaves it grey."""
    pixels = numpy.concatenate([numpy.asarray(p)[::2, ::2].reshape(-1, 3) for p in pictures[::max(1, len(pictures) // 6)]])
    vivid = pixels[(pixels.max(1).astype(int) - pixels.min(1) > 110) | (pixels.min(1) > 190)]
    def pick(some, count):
        side = int(len(some) ** 0.5)
        return Image.fromarray(some[:side * side].reshape(side, side, 3)).quantize(count, method=Image.MEDIANCUT).getpalette()[:count * 3]
    halves = [(pixels, 160), (vivid, 95)] if len(vivid) > 1000 else [(pixels, 255)]
    palette = Image.new('P', (1, 1))
    palette.putpalette((sum((pick(*h) for h in halves), []) + [0] * 768)[:765] + [0, 0, 0])
    return palette


def main():
    out, parts = sys.argv[1], sys.argv[2:]
    font = ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', 17)
    done, holds = [], []
    for part in parts:
        run, name, seconds, caption = re.match(r'(.:[^:]*):([^:@]*)(?:@([-.,\d]+))?:?(.*)$', part).groups()
        pictures, crop = [], CROP
        if name[0] == '#':
            paths, (x, y) = [os.path.join(run, name[1:].zfill(2) + '.tga')], map(float, seconds.split(','))
            crop = (x, y, x + 0.5, y + 0.5)
        else:
            paths = frames(run, name)
        if seconds and name[0] != '#':
            count = round(abs(float(seconds)) * FPS)
            paths = paths[-count:] if float(seconds) < 0 else paths[:count]
        for path in paths:
            picture = Image.open(path).convert('RGB')
            picture = picture.crop([round(c * picture.size[i % 2]) for i, c in enumerate(crop)])
            picture = picture.resize((WIDTH, picture.height * WIDTH // picture.width // 2 * 2), Image.LANCZOS)
            if caption:
                draw = ImageDraw.Draw(picture)
                draw.text((12, picture.height - 32), caption, font=font, fill=(255, 235, 190), stroke_width=2, stroke_fill=(0, 0, 0))
            pictures.append(picture)
            holds.append(1000 // FPS)
        holds[-1] = 1800 if name[0] == '#' else 700
        palette, before = colours(pictures), None
        for picture in pictures:
            now = numpy.array(picture)
            if before is not None:
                still = numpy.abs(now.astype(int) - before).max(2) < STILL
                now[still] = before[still]
            before = now
            done.append(Image.fromarray(now).quantize(palette=palette, dither=Image.NONE))
    done[0].save(out, save_all=True, append_images=done[1:], duration=holds, loop=0, optimize=False)
    print('%s: %d frames, %.1f MB' % (out, len(done), os.path.getsize(out) / 1e6))


if __name__ == '__main__':
    main()
