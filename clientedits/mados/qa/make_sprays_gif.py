#!/usr/bin/env python3
"""The GIF of the sprays: bursts of screenshots from one or more runs of sprays.lua, one after the other.

usage: make_sprays_gif.py <out.gif> <run folder>:<burst name>[:<caption>] ...

A burst's name is what the log calls it ("burst wall from shot 1" is "wall").
"""
import glob
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

WIDTH, FPS = 640, 12


def frames(run, name):
    log = open(os.path.join(run, 'MadosSelfTestLog.lua'), encoding='utf-8', errors='replace').read()
    start = re.search(r'burst %s from shot (\d+)' % re.escape(name), log)
    end = re.search(r'burst ends at shot (\d+)', log[start.end():])
    shots = {int(os.path.basename(p).split('.')[0]): p for p in glob.glob(os.path.join(run, '*.tga'))}
    return [shots[n] for n in range(int(start.group(1)), int(end.group(1)) + 1) if n in shots]


def main():
    out, parts = sys.argv[1], sys.argv[2:]
    font = ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', 17)
    pictures, holds = [], []
    for part in parts:
        run, name, caption = re.match(r'(.:[^:]*):([^:]*):?(.*)$', part).groups()
        for path in frames(run, name):
            picture = Image.open(path).convert('RGB')
            picture = picture.resize((WIDTH, picture.height * WIDTH // picture.width), Image.LANCZOS)
            if caption:
                draw = ImageDraw.Draw(picture)
                draw.text((12, picture.height - 32), caption, font=font, fill=(255, 235, 190), stroke_width=2, stroke_fill=(0, 0, 0))
            pictures.append(picture)
            holds.append(1000 // FPS)
        holds[-1] = 700
    palette = Image.new('RGB', (WIDTH, pictures[0].height * min(6, len(pictures))))
    for i in range(min(6, len(pictures))):      # one palette for all, or the picture shimmers
        palette.paste(pictures[i * (len(pictures) - 1) // max(1, min(6, len(pictures)) - 1)], (0, i * pictures[0].height))
    palette = palette.quantize(255, method=Image.MEDIANCUT)
    done = [p.quantize(palette=palette, dither=Image.FLOYDSTEINBERG) for p in pictures]
    done[0].save(out, save_all=True, append_images=done[1:], duration=holds, loop=0, optimize=False)
    print('%s: %d frames, %.1f MB' % (out, len(done), os.path.getsize(out) / 1e6))


if __name__ == '__main__':
    main()
