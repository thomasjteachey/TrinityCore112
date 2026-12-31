#!/usr/bin/env python3
"""The GIF of /fart from a run of fart.lua, at the speed of the game.

usage: make_fart_gif.py <run folder> <out.gif> [film ...]        films: side, front, behind (default: side front)
"""
import re
import sys
from pathlib import Path

import numpy
from PIL import Image

WIDTH, STEP = 420, 0.1                   # seconds per picture (a GIF counts in hundredths)
CROP = (0.33, 0.30, 0.73, 0.92)          # the player, and room for whoever is watching


def films(run):
    """The pictures of each film with their times. The client skips a picture while it still writes the one before, so
    the numbers in the log are not the files': the files' own times count, and a pause starts the next film."""
    log = (run / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
    files = sorted((p for p in run.iterdir() if re.fullmatch(r'\d+\.(jpe?g|tga)', p.name, re.I)), key=lambda p: int(p.stem))
    groups, last = [], None
    for p in files:
        at = p.stat().st_mtime
        if last is None or at - last > 0.8:
            groups.append([])
        groups[-1].append((at, p))
        last = at
    names = re.findall(r'FART film ([\w ]+)', log)[-len(groups):]      # the log goes on from run to run
    return dict(zip(names, groups))


def main():
    run, out, names = Path(sys.argv[1]), sys.argv[2], sys.argv[3:] or ['side', 'front']
    pictures = []
    for name in names:
        shots, count = films(run)[name], 0
        while count * STEP <= shots[-1][0] - shots[0][0]:       # the last picture taken before each moment
            file = [p for at, p in shots if at <= shots[0][0] + count * STEP + 0.001][-1]
            picture = Image.open(file).convert('RGB')
            w, h = picture.size
            picture = picture.crop((int(CROP[0] * w), int(CROP[1] * h), int(CROP[2] * w), int(CROP[3] * h)))
            pictures.append(picture.resize((WIDTH, round(WIDTH * picture.height / picture.width)), Image.LANCZOS))
            count += 1
    # One palette for all, or the picture shimmers; most of it for the player and the cloud, or the cloud turns blue.
    def pick(some, count):
        strip = Image.new('RGB', (some[0].width, sum(p.height for p in some)))
        for i, p in enumerate(some):
            strip.paste(p, (0, i * p.height))
        return strip.quantize(count, method=Image.MEDIANCUT).getpalette()[:count * 3]
    w, h = pictures[0].size
    middle = [p.crop((int(w * 0.18), int(h * 0.12), int(w * 0.62), int(h * 0.92))) for p in pictures]
    # The cloud alone: the pixels that change against the first picture of the film and are more green and blue than red.
    cloud = []
    for p, first in ((p, middle[0]) for p in middle):
        a, b = numpy.asarray(p).astype(int), numpy.asarray(first).astype(int)
        cloud.append(numpy.asarray(p)[(abs(a - b).sum(2) > 60) & (a[..., 1] > a[..., 0] + 15) & (a[..., 2] > a[..., 0])])
    cloud = numpy.concatenate(cloud)
    side = int(len(cloud) ** 0.5)
    colours = pick(pictures[::6], 80) + pick(middle[::3], 96) + pick([Image.fromarray(cloud[:side * side].reshape(side, side, 3))], 80)
    palette = Image.new('P', (1, 1))
    palette.putpalette(colours + [0] * (768 - len(colours)))
    frames = [p.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG) for p in pictures]
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=int(STEP * 1000), loop=0, optimize=True)
    print(out, len(frames), 'pictures,', Path(out).stat().st_size // 1024, 'KB')


main()
