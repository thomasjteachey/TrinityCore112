"""python make_crunch_gifs.py <qa run folder of crunch.lua, act show> <out folder> [crop x0,y0,x1,y1 as parts of the picture]

The same crit, block and parry with Crunch off, at 40% and at 100%, side by side:
  crunch_0_40_100.gif       at the speed of the game
  crunch_slow.gif           the crit alone, four times slower: the freeze is a few hundredths of a second
  crunch_running.gif        a crit on the run, at the speed of the game and then four times slower
The client takes its pictures when it can, so each moment of the GIF shows the last picture taken before it.
"""

from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont

HEIGHT = 240         # each GIF stays under 8 MB
LABELS = {"0": "Off", "0.4": "40%", "1": "100%"}


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    crop = [float(v) for v in sys.argv[3].split(",")] if len(sys.argv) > 3 else [0.34, 0.15, 0.83, 0.93]
    out.mkdir(parents=True, exist_ok=True)
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    log = log[log.rindex("CRUNCH crunch starts"):]           # the saved log holds earlier runs too
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    fights, runs, now = {}, {}, None
    for at, what in re.findall(r"([\d.]+) CRUNCH (burst \S+ \S+|shot \d+)", log):
        if what.startswith("burst"):
            label = what.split()[1:]
            acts = {"fight": fights, "run": runs}.get(label[0])
            now = acts.setdefault(label[1], []) if acts is not None else None
            start = float(at)
        elif now is not None:
            now.append((float(at) - start, shots[int(what.split()[1]) - 1]))
    for value, taken in [*fights.items(), *runs.items()]:
        gaps = [b[0] - a[0] for a, b in zip(taken, taken[1:])]
        print("%s: %d pictures, %.0f ms apart, %.0f at most" % (value, len(taken), 1000 * sum(gaps) / len(gaps), 1000 * max(gaps)))
    save(fights, crop, out / "crunch_0_40_100.gif", [i * 0.04 for i in range(int(4.9 / 0.04))], 40)
    save(fights, crop, out / "crunch_slow.gif", [0.3 + i * 0.01 for i in range(110)], 40)
    if runs:
        crop = [crop[0], crop[1], min(1.0, crop[2] + 0.1), crop[3]] if len(sys.argv) <= 3 else crop      # he runs out of the middle
        save(runs, crop, out / "crunch_running.gif", [i * 0.04 for i in range(43)] + [0.35 + i * 0.01 for i in range(90)], 40)


def save(bursts, crop, path, moments, duration):
    font = ImageFont.truetype("arial.ttf", 20)
    cache = {}

    def cell(value, shot):
        if shot not in cache:
            image = Image.open(shot)
            image.draft("RGB", (image.width // 2, image.height // 2))
            w, h = image.size
            image = image.convert("RGB").crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
            image = image.resize((int(HEIGHT * image.width / image.height), HEIGHT), Image.LANCZOS)
            draw = ImageDraw.Draw(image)
            draw.text((11, 9), LABELS.get(value, value), font=font, fill=(0, 0, 0))
            draw.text((10, 8), LABELS.get(value, value), font=font, fill=(255, 255, 255))
            cache[shot] = image
        return cache[shot]

    frames = []
    for moment in moments:
        cells = [cell(value, next((s for t, s in reversed(taken) if t <= moment), taken[0][1])) for value, taken in bursts.items()]
        frame = Image.new("RGB", (sum(c.width for c in cells) + 4 * (len(cells) - 1), HEIGHT), (20, 20, 20))
        x = 0
        for c in cells:
            frame.paste(c, (x, 0))
            x += c.width + 4
        frames.append(frame)
    # One palette for the whole GIF, from pictures all along it: the colours do not flicker.
    sample = frames[::max(1, len(frames) // 8)]
    sheet = Image.new("RGB", (frames[0].width, HEIGHT * len(sample)))
    for i, frame in enumerate(sample):
        sheet.paste(frame, (0, HEIGHT * i))
    palette = sheet.quantize(255, method=Image.Quantize.MAXCOVERAGE)
    frames = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=duration, loop=0, optimize=False)
    print(path, path.stat().st_size // 1024, "KB")


main()
