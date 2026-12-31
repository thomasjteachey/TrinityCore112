"""python make_play_of_the_game_gif.py <qa run folder of play_of_the_game.lua> <out.gif> [match: watch or escape] [width] [seconds]

The end of a match as it was filmed: the last moment of the match, the play, the final scores. 12 frames a second.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image

FPS = 12


def burst(run, match, seconds):
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    log = log[log.rindex("run starts"):]        # the saved log may hold earlier runs too
    first = int(re.search(rf"PLAY {match}: burst from shot (\d+)", log)[1])
    last = int(re.search(rf"PLAY {match}: burst ended at shot (\d+)", log)[1])
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    return shots[first - 1:min(last, first + int(seconds * FPS) - 1)]


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    match = sys.argv[3] if len(sys.argv) > 3 else "watch"
    width = int(sys.argv[4]) if len(sys.argv) > 4 else 800
    shots = burst(run, match, float(sys.argv[5]) if len(sys.argv) > 5 else 60)

    def load(path):
        image = Image.open(path).convert("RGB")
        return np.asarray(image.resize((width, round(width * image.height / image.width)), Image.LANCZOS)).astype(np.int16)

    with ThreadPoolExecutor(6) as pool:
        pictures = list(pool.map(load, shots))
    # What hardly changed keeps its old colour (the pictures are JPEGs): black and still parts then cost next to nothing.
    shown, frames = pictures[0], []
    for now in pictures:
        shown = np.where(np.abs(now - shown).max(axis=2, keepdims=True) > 12, now, shown)
        frames.append(Image.fromarray(shown.astype(np.uint8)))
    # One palette from all along it: the colours do not flicker.
    picks = frames[:: max(1, len(frames) // 8)]
    sheet = Image.new("RGB", (width, frames[0].height * len(picks)))
    for i, frame in enumerate(picks):
        sheet.paste(frame, (0, i * frame.height))
    palette = sheet.quantize(254, method=Image.Quantize.MEDIANCUT)
    flat = [np.asarray(frame.quantize(palette=palette, dither=Image.Dither.NONE)) for frame in frames]
    # Colour 255 is see-through: only what changed since the picture before is stored.
    images = []
    for i, frame in enumerate(flat):
        image = Image.fromarray(frame if i == 0 else np.where(frame == flat[i - 1], 255, frame).astype(np.uint8), "P")
        image.putpalette(palette.getpalette())
        images.append(image)
    out.parent.mkdir(parents=True, exist_ok=True)
    images[0].save(out, save_all=True, append_images=images[1:], duration=1000 // FPS, loop=0, optimize=False, disposal=1, transparency=255)
    print(out, len(images), "frames,", out.stat().st_size // 1024, "KB")


if __name__ == "__main__":
    main()
