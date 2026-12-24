"""python make_cloth_gifs.py <qa run folder of cloth.lua> <out folder> [crop x0,y0,x1,y1 as parts of the picture]

One GIF an outfit: the runs with the cloth physics off, at half and at full strength side by side, 12 frames a second.
"""

from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont

LABELS = {"0": "Off", "0.5": "Medium", "1": "Full"}


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    crop = [float(v) for v in sys.argv[3].split(",")] if len(sys.argv) > 3 else [0.28, 0.12, 0.72, 0.95]
    out.mkdir(parents=True, exist_ok=True)
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    bursts, at = {}, None
    for line in re.findall(r"CLOTH (burst .*?)\"", log):
        start = re.match(r"burst (\w+) (\S+) from shot (\d+)", line)
        if start:
            at = (start[1], start[2], int(start[3]))
        else:
            bursts.setdefault(at[0], {})[at[1]] = (at[2], int(re.search(r"shot (\d+)", line)[1]))
    font = ImageFont.truetype("arial.ttf", 20)
    for outfit, runs in bursts.items():
        length = min(b - a + 1 for a, b in runs.values())
        frames = []
        for i in range(length):
            cells = []
            for value, (first, _) in runs.items():
                image = Image.open(shots[first - 1 + i]).convert("RGB")
                w, h = image.size
                image = image.crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
                image = image.resize((int(400 * image.width / image.height), 400), Image.LANCZOS)
                draw = ImageDraw.Draw(image)
                draw.text((11, 9), LABELS.get(value, value), font=font, fill=(0, 0, 0))
                draw.text((10, 8), LABELS.get(value, value), font=font, fill=(255, 255, 255))
                cells.append(image)
            frame = Image.new("RGB", (sum(c.width for c in cells) + 4 * (len(cells) - 1), 400), (20, 20, 20))
            x = 0
            for cell in cells:
                frame.paste(cell, (x, 0))
                x += cell.width + 4
            frames.append(frame.quantize(128, dither=Image.Dither.NONE))
        path = out / ("cloth_%s.gif" % outfit)
        frames[0].save(path, save_all=True, append_images=frames[1:], duration=83, loop=0, optimize=False)
        print(path, length, "frames", path.stat().st_size // 1024, "KB")


if __name__ == "__main__":
    main()
