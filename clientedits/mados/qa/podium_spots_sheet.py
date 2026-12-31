"""python podium_spots_sheet.py <qa run folder of podium_spots.lua>: all its pictures on one sheet, places.jpg, with their maps and places."""
from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw

WIDTH, COLUMNS = 640, 3
run = Path(sys.argv[1])
log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
log = log[log.rindex("SPOT run starts"):]
names, where = {}, "?"
for line in log.splitlines():
    if found := re.search(r"SPOT map (.*?), ", line):
        where = found[1]
    elif found := re.search(r"SPOT picture (\d+): ([-\d. ]+)", line):
        names[int(found[1])] = f"{found[1]}  {where}  {found[2]}"
shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
if not shots:
    sys.exit("no pictures")
height = round(WIDTH * Image.open(shots[0]).height / Image.open(shots[0]).width)
sheet = Image.new("RGB", (WIDTH * COLUMNS, height * -(-len(shots) // COLUMNS)))
for i, path in enumerate(shots):
    at = (i % COLUMNS * WIDTH, i // COLUMNS * height)
    sheet.paste(Image.open(path).convert("RGB").resize((WIDTH, height), Image.LANCZOS), at)
    draw = ImageDraw.Draw(sheet)
    text = names.get(i + 1, "?")
    draw.rectangle((at[0], at[1], at[0] + draw.textlength(text) + 8, at[1] + 14), fill=(0, 0, 0))
    draw.text((at[0] + 4, at[1] + 2), text, fill=(255, 255, 255))
sheet.save(run / "places.jpg", quality=88)
print("sheet:", run / "places.jpg")
