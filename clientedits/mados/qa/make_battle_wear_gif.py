"""One GIF of battle wear from the filmed stretches of a battle_wear_life.lua run.

    python make_battle_wear_gif.py <out.gif> <run folder> [<run folder> ...] [stretch=from:to:step:x,y,w,h ...]

A stretch is snow, mud, wash or fight; from and to are pictures of it counted from 0 (empty: all of them), step skips
some, and x,y,w,h is the crop in the screenshot. They are shown in the order given. Without any, all that the runs
have, cropped to the middle.
"""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

CAPTIONS = {
    "snow": "Snow settles while it falls",
    "mud": "Mud from running in the rain",
    "fight": "Blood from a close fight",
    "wash": "Deep water washes it off",
}
SIZE = (480, 360)


def stretches(run):
    # The saved log goes on from run to run: the last scenario in it is this one.
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf8", errors="replace")
    log = log[max(log.rfind(mark) for mark in ("WEAR in Winterspring", "WEAR in Durotar")):]
    pictures = sorted((p for p in run.iterdir() if p.stem.isdigit()), key=lambda p: int(p.stem))
    found, name, first = {}, None, 0
    for line in log.splitlines():
        if m := re.search(r"WEAR film (\w+) from (\d+) at (\d+)", line):
            name, first, rate = m[1], int(m[2]), int(m[3])
        elif (m := re.search(r"WEAR film ends at (\d+)", line)) and name:
            found[name] = (pictures[first - 1:int(m[1])], rate)
            name = None
    return found


def main():
    out = Path(sys.argv[1])
    found = {}
    for run in sys.argv[2:]:
        if "=" not in run:
            found.update(stretches(Path(run)))
    wanted = [a for a in sys.argv[2:] if "=" in a] or [name for name in CAPTIONS if name in found]
    frames, times = [], []
    font = ImageFont.truetype("arialbd.ttf", 22)
    for spec in wanted:
        name, _, rest = spec.partition("=")
        pictures, rate = found[name]
        start, stop, step, crop = (rest.split(":") + ["", "", "", ""])[:4]
        pictures = pictures[int(start or 0):int(stop) if stop else None:int(step or 1)]
        for picture in pictures:
            image = Image.open(picture).convert("RGB")
            if crop:
                x, y, w, h = map(int, crop.split(","))
            else:
                h = image.height * 3 // 4
                w = h * SIZE[0] // SIZE[1]
                x, y = (image.width - w) // 2, (image.height - h) // 2
            image = image.crop((x, y, x + w, y + h)).resize(SIZE, Image.LANCZOS)
            draw = ImageDraw.Draw(image)
            draw.text((16, SIZE[1] - 40), CAPTIONS[name], font=font, fill="white", stroke_width=3, stroke_fill="black")
            frames.append(image)
            times.append(100)
        times[-1] = 900
    # one palette for all of it, or the colours jump between the stretches
    sample = Image.new("RGB", (SIZE[0], SIZE[1] * min(len(frames), 12)))
    for k in range(min(len(frames), 12)):
        sample.paste(frames[k * len(frames) // min(len(frames), 12)], (0, k * SIZE[1]))
    palette = sample.quantize(255, method=Image.Quantize.MEDIANCUT)
    small = [f.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG) for f in frames]
    small[0].save(out, save_all=True, append_images=small[1:], duration=times, loop=0, optimize=False)
    print(f"{out}: {len(frames)} pictures, {out.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
