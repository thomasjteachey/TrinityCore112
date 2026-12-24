"""python make_cloth_gifs.py <qa run folder of cloth.lua> <out folder> [crop x0,y0,x1,y1 as parts of the picture]

One GIF an outfit: the runs with the cloth physics off, at half and at full strength side by side, 12 frames a second.
They run at the same time, so that each picture shows the three at the same point of the course.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont

HEIGHT = 400
LABELS = {"0": "Off", "0.5": "Medium", "1": "Full"}


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    crop = [float(v) for v in sys.argv[3].split(",")] if len(sys.argv) > 3 else [0.28, 0.12, 0.72, 0.95]
    out.mkdir(parents=True, exist_ok=True)
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    log = log[log.rindex("CLOTH clothPhysics starts"):]      # the saved log holds earlier runs too
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    bursts, at = {}, None
    for line in re.findall(r"CLOTH (burst .*?)\"", log):
        start = re.match(r"burst (\w+) (\S+) from shot (\d+)", line)
        if start:
            if at:
                bursts[at[0]][at[1]] = (at[2], int(start[3]) - 1)
            at = (start[1], start[2], int(start[3]))
            bursts.setdefault(at[0], {})[at[1]] = (at[2], len(shots))
    font = ImageFont.truetype("arial.ttf", 20)
    with ThreadPoolExecutor(4) as pool:
        for path in pool.map(lambda item: gif(*item, shots, crop, font, out), bursts.items()):
            print(path, path.stat().st_size // 1024, "KB")


def gif(outfit, runs, shots, crop, font, out):
    frames = []
    for i in range(min(b - a + 1 for a, b in runs.values())):
        cells = []
        for value, (first, _) in runs.items():
            image = Image.open(shots[first - 1 + i])
            w, h = image.size
            image.draft("RGB", (w // 2, h // 2))
            w, h = image.size
            image = image.convert("RGB").crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
            image = image.resize((int(HEIGHT * image.width / image.height), HEIGHT), Image.LANCZOS)
            draw = ImageDraw.Draw(image)
            draw.text((11, 9), LABELS.get(value, value), font=font, fill=(0, 0, 0))
            draw.text((10, 8), LABELS.get(value, value), font=font, fill=(255, 255, 255))
            cells.append(image)
        frame = Image.new("RGB", (sum(c.width for c in cells) + 4 * (len(cells) - 1), HEIGHT), (20, 20, 20))
        x = 0
        for cell in cells:
            frame.paste(cell, (x, 0))
            x += cell.width + 4
        frames.append(frame)
    # One palette for the whole GIF, from pictures all along it: the colours do not flicker.
    sample = frames[::max(1, len(frames) // 8)]
    sheet = Image.new("RGB", (frames[0].width, HEIGHT * len(sample)))
    for i, frame in enumerate(sample):
        sheet.paste(frame, (0, HEIGHT * i))
    palette = sheet.quantize(255, method=Image.Quantize.MAXCOVERAGE)
    frames = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    path = out / ("cloth_%s.gif" % outfit)
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=80, loop=0, optimize=False)
    return path


if __name__ == "__main__":
    main()
