"""python make_charfight_gif.py <qa run folder of charfight.lua> <out.gif> [width] [frames a second]

The pictures of the glue script's "FRAME <number of the picture> <time>" lines, each shown for as long as it was on the screen.
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from PIL import Image


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    width = int(sys.argv[3]) if len(sys.argv) > 3 else 800
    rate = float(sys.argv[4]) if len(sys.argv) > 4 else 12
    log = (run / "DevClientAutomation.log").read_text(errors="replace")
    frames = [(int(n), float(t)) for n, t in re.findall(r"^FRAME (\d+) ([\d.]+)", log, re.M)]
    taken = max(int(n) for n in re.findall(r"^(?:FRAME|shot) (\d+)", log, re.M))
    shots = {int(p.stem): p for p in run.glob("*.tga") if p.stem.isdigit()}
    assert len(shots) == taken, f"{taken} pictures in the log, {len(shots)} in the folder"
    print(f"{len(frames)} pictures, {len(frames) / (frames[-1][1] - frames[0][1]):.1f} a second")
    with tempfile.TemporaryDirectory() as folder:
        at, count = frames[0][1], 0
        for i, (number, time) in enumerate(frames):
            until = frames[i + 1][1] if i + 1 < len(frames) else time + 0.5
            image = None
            while at < until:
                if image is None:
                    image = Image.open(shots[number]).convert("RGB")
                    image = image.resize((width, round(image.height * width / image.width)), Image.LANCZOS)
                image.save(Path(folder) / f"{count:04d}.png")
                at, count = at + 1 / rate, count + 1
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(rate), "-i", str(Path(folder) / "%04d.png"),
                        "-vf", "split[a][b];[a]palettegen=max_colors=160:stats_mode=full[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle",
                        str(out)], check=True)
    print(out, out.stat().st_size // 1024, "KB,", count, "frames")


main()
