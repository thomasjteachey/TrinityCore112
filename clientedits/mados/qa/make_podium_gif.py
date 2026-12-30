"""python make_podium_gif.py <qa run folder of victory_podium.lua> <out.gif> [x0,y0,x1,y1 as parts of the picture] [width] [seconds]

The burst the scenario takes from the end of the match on, 12 frames a second.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    crop = [float(v) for v in (sys.argv[3] if len(sys.argv) > 3 else "0,0,1,1").split(",")]
    width = int(sys.argv[4]) if len(sys.argv) > 4 else 960
    seconds = float(sys.argv[5]) if len(sys.argv) > 5 else 60
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    log = log[log.rindex("POD where "):]       # the saved log may hold earlier runs too
    first = int(re.search(r"POD burst from shot (\d+)", log)[1])
    last = int(re.search(r"POD burst ended at shot (\d+)", log)[1])
    last = min(last, first + int(seconds * 12) - 1)
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))

    def load(path):
        image = Image.open(path).convert("RGB")
        w, h = image.size
        image = image.crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
        return image.resize((width, round(width * image.height / image.width)), Image.LANCZOS)

    with ThreadPoolExecutor(6) as pool:
        frames = list(pool.map(load, shots[first - 1:last]))
    # What hardly changed keeps its old colour (the pictures are JPEGs): a still background then costs next to nothing.
    shown = np.asarray(frames[0]).astype(np.int16)
    for i, frame in enumerate(frames):
        now = np.asarray(frame).astype(np.int16)
        moved = np.abs(now - shown).max(axis=2, keepdims=True) > 14
        shown = np.where(moved, now, shown)
        frames[i] = Image.fromarray(shown.astype(np.uint8))
    # One palette for the whole GIF, from pictures all along it: the colours do not flicker.
    picks = frames[:: max(1, len(frames) // 6)]
    sheet = Image.new("RGB", (width, frames[0].height * len(picks)))
    for i, frame in enumerate(picks):
        sheet.paste(frame, (0, i * frame.height))
    palette = sheet.quantize(254, method=Image.Quantize.MEDIANCUT)
    frames = [np.asarray(f.quantize(palette=palette, dither=Image.Dither.NONE)) for f in frames]
    # Colour 255 is see-through: only what changed since the picture before is stored.
    frames = [frames[0]] + [np.where(now == before, 255, now).astype(np.uint8) for before, now in zip(frames, frames[1:])]
    images = []
    for frame in frames:
        image = Image.fromarray(frame, "P")
        image.putpalette(palette.getpalette())
        images.append(image)
    frames = images
    out.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=83, loop=0, optimize=False, disposal=1, transparency=255)
    print(out, len(frames), "frames,", out.stat().st_size // 1024, "KB")


main()
