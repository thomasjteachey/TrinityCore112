"""python flop_gif.py <qa run folder of flop.lua or silly_moves.lua> <out folder> [burst ...]

One GIF per burst of flop.lua (hill, stairs, flat, wobble), at the speed of the game, and looks.jpg: the silly graphics side by side.
"""

from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont

WIDTH = 480
LOOKS = ["Off", "PlayStation 1", "Game Boy", "Pencil sketch", "Toy world"]


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    tag = "SILLY" if "SILLY act" in log else "FLOP"
    log = log[log.rindex(tag + " act " + re.findall(tag + r" act (\w+)", log)[0]):]        # the saved log holds earlier runs too
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    wanted = sys.argv[3:] or ["hill", "stairs", "flat", "wobble", "fight", "run", "ride"]
    for name, first, last in re.findall(tag + r" burst (\w+) from shot (\d+).*?burst ends at shot (\d+)", log, re.S):
        if name in wanted:
            frames = [small(shot, WIDTH).quantize(128, dither=Image.Dither.NONE) for shot in shots[int(first) - 1:int(last)]]
            frames[0].save(out / f"{tag.lower()}_{name}.gif", save_all=True, append_images=frames[1:], duration=1000 // 12, loop=0, optimize=True)
            print(f"{tag.lower()}_{name}.gif: {len(frames)} pictures, {(out / f'{tag.lower()}_{name}.gif').stat().st_size / 1e6:.1f} MB")
    looks = [(int(mode), shots[int(shot) - 1]) for shot, mode in re.findall(r"FLOP shot (\d+) look (\d)", log)]
    if looks:
        cells = [small(shot, 640) for _, shot in looks]
        w, h = cells[0].size
        sheet = Image.new("RGB", (w * 2, h * ((len(cells) + 1) // 2)))
        font = ImageFont.truetype("arial.ttf", 22)
        for i, ((mode, _), cell) in enumerate(zip(looks, cells)):
            draw = ImageDraw.Draw(cell)
            draw.text((11, 9), LOOKS[mode], font=font, fill=(0, 0, 0))
            draw.text((10, 8), LOOKS[mode], font=font, fill=(255, 255, 255))
            sheet.paste(cell, (i % 2 * w, i // 2 * h))
        sheet.save(out / "looks.jpg", quality=90)


def small(path, width):
    image = Image.open(path).convert("RGB")
    return image.resize((width, image.height * width // image.width), Image.LANCZOS)


if __name__ == "__main__":
    main()
