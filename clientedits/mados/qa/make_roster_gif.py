"""python make_roster_gif.py <qa run folder of roster_gif.lua> <out.gif> [width] [frames a second]

The pictures the glue script took, each shown for as long as it was on the screen.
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
    times = [float(t) for t in re.findall(r"^FRAME ([\d.]+)", (run / "DevClientAutomation.log").read_text(errors="replace"), re.M)]
    shots = sorted((p for p in run.glob("*.tga") if p.stem.isdigit()), key=lambda p: int(p.stem))
    assert len(times) == len(shots), f"{len(times)} times, {len(shots)} pictures"
    print(f"{len(shots)} pictures, {len(shots) / (times[-1] - times[0]):.1f} a second")
    with tempfile.TemporaryDirectory() as folder:
        at, count = times[0], 0
        for i, time in enumerate(times):
            until = times[i + 1] if i + 1 < len(times) else time + 1
            image = None
            while at < until:
                if image is None:
                    image = Image.open(shots[i]).convert("RGB")
                    image = image.resize((width, round(image.height * width / image.width)), Image.LANCZOS)
                image.save(Path(folder) / f"{count:04d}.png")
                at, count = at + 1 / rate, count + 1
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(rate), "-i", str(Path(folder) / "%04d.png"),
                        "-vf", "split[a][b];[a]palettegen=max_colors=160:stats_mode=full[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle",
                        str(out)], check=True)
    print(out, out.stat().st_size // 1024, "KB,", count, "frames")


main()
