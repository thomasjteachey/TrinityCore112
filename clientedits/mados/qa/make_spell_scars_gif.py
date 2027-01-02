#!/usr/bin/env python3
"""The GIF of the scars from a run of spell_scars.lua, at the speed of the game.

usage: make_spell_scars_gif.py <run folder> <out.gif> [film ...]        films: frost, fire, strike (default: all)
"""
import re
import sys
from pathlib import Path

from PIL import Image

WIDTH, STEP = 640, 0.1


def groups(run):
    """The films' pictures with their times: a pause starts the next one, a still is a group of one."""
    log = (run / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
    log = log[log.rfind('SCARS still before'):]                     # the log goes on from run to run
    files = sorted((p for p in run.iterdir() if re.fullmatch(r'\d+\.(jpe?g|tga)', p.name, re.I)), key=lambda p: int(p.stem))
    found, last = [], None
    for p in files:
        at = p.stat().st_mtime
        if last is None or at - last > 0.9:
            found.append([])
        found[-1].append((at, p))
        last = at
    return dict(zip([' '.join(n) for n in re.findall(r'SCARS (film|still) (\w+)', log)], found))


def main():
    run, out, names = Path(sys.argv[1]), sys.argv[2], sys.argv[3:] or ['frost', 'fire', 'strike']
    pictures, all_ = [], groups(run)
    print({k: len(v) for k, v in all_.items()})
    for name in names:
        shots, count = all_['film ' + name], 0
        while count * STEP <= shots[-1][0] - shots[0][0]:
            p = Image.open([p for at, p in shots if at <= shots[0][0] + count * STEP + 0.001][-1]).convert('RGB')
            pictures.append(p.resize((WIDTH, round(WIDTH * p.height / p.width)), Image.LANCZOS))
            count += 1
    strip = Image.new('RGB', (WIDTH, pictures[0].height * len(pictures[::6])))
    for i, p in enumerate(pictures[::6]):
        strip.paste(p, (0, i * p.height))
    palette = strip.quantize(255, method=Image.MEDIANCUT)
    frames = [p.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG) for p in pictures]
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=int(STEP * 1000), loop=0, optimize=True)
    print(out, len(frames), 'pictures,', Path(out).stat().st_size // 1024, 'KB')


main()
