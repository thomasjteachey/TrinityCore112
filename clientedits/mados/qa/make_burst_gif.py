"""python make_burst_gif.py <qa run folder> <out.gif> <burst>[@shot][=caption] [<burst>[@shot][=caption] ...] [--crop x0,y0,x1,y1] [--height 420] [--slow 1]

One GIF of one or more bursts of screenshots, one after the other. A burst is what a scenario logs as
"burst <name> from shot <n>" (dropped_weapons.lua, ragdoll.lua); it ends where the next burst or single shot starts,
or after --seconds. @46 starts it at shot 46 instead of its first one. --crop is in parts of the picture, --slow 2 plays at half speed.
"""

import argparse
from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("run", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("bursts", nargs="+")
    parser.add_argument("--crop", default="0,0,1,1")
    parser.add_argument("--height", type=int, default=420)
    parser.add_argument("--slow", type=float, default=1.0)
    parser.add_argument("--seconds", type=float, default=3.5)
    args = parser.parse_args()
    crop = [float(v) for v in args.crop.split(",")]
    log = args.run / "new-lines.txt"        # this run's own lines; the whole log has earlier runs' in it
    log = (log if log.exists() else args.run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    shots = {int(p.stem): p for p in args.run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)}
    marks = [(int(n), name) for name, n in re.findall(r"burst (.+?) from shot (\d+)", log)]
    single = [int(n) for n in re.findall(r" shot (\d+) ", log)]
    font = ImageFont.truetype("arial.ttf", 20)
    frames = []
    for spec in args.bursts:
        name, _, caption = spec.partition("=")
        name, _, start = name.partition("@")
        first = int(start) if start else [n for n, mark in marks if mark == name][-1]
        last = min([n for n in [n for n, _ in marks] + single if n > first] + [max(shots) + 1, first + int(args.seconds * 12)])
        for n in range(first, last):
            image = Image.open(shots[n]).convert("RGB")
            w, h = image.size
            image = image.crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
            image = image.resize((int(args.height * image.width / image.height), args.height), Image.LANCZOS)
            if caption:
                draw = ImageDraw.Draw(image)
                draw.text((11, 9), caption, font=font, fill=(0, 0, 0))
                draw.text((10, 8), caption, font=font, fill=(255, 255, 255))
            frames.append(image)
    # One palette for the whole GIF, from pictures all along it: the colours do not flicker.
    sample = frames[::max(1, len(frames) // 8)]
    sheet = Image.new("RGB", (frames[0].width, args.height * len(sample)))
    for i, frame in enumerate(sample):
        sheet.paste(frame, (0, args.height * i))
    palette = sheet.quantize(255, method=Image.Quantize.MEDIANCUT)
    frames = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(args.out, save_all=True, append_images=frames[1:], duration=int(80 * args.slow), loop=0, optimize=False)
    print(args.out, len(frames), "pictures", args.out.stat().st_size // 1024, "KB")


if __name__ == "__main__":
    main()
