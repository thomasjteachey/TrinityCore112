#!/usr/bin/env python3
"""The GIF of the scars from a run of spell_scars.lua, at the speed of the game.

usage: make_spell_scars_gif.py <run folder> <out.gif> [film ...]        films: frost, fire, strike (default), heal
"""
import re
import sys
from pathlib import Path

from PIL import Image

WIDTH, STEP = 640, 0.1


def groups(run):
    """The pictures of each film and still with their times: whatever was taken after its line in the log."""
    log = (run / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
    log = log[log.rfind('\n', 0, log.rfind('SCARS still before')):]      # the log goes on from run to run
    marks = [(float(at), name) for at, name in re.findall(r'"([\d.]+) SCARS ((?:film|still) \w+)', log)]
    files = sorted((p for p in run.iterdir() if re.fullmatch(r'\d+\.(jpe?g|tga)', p.name, re.I)), key=lambda p: int(p.stem))
    start = files[0].stat().st_mtime - marks[0][0]                      # the first picture is the first still
    found = {name: [] for _, name in marks}
    for p in files:
        at = p.stat().st_mtime
        found[[name for since, name in marks if since <= at - start + 0.05][-1]].append((at, p))
    return found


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
