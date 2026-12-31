"""python battle_wear_sheet.py <qa run folder> [crop x0,y0,x1,y1 as parts of the picture] [cell height]

Lays the labelled pictures of a battle_wear_*.lua run out in one sheet (sheet.png in the run folder) and prints the
run's CHECK lines. The labels are the log's "shot N <label>" lines."""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

run = Path(sys.argv[1])
crop = [float(v) for v in sys.argv[2].split(',')] if len(sys.argv) > 2 else [0.33, 0.10, 0.67, 0.95]
height = int(sys.argv[3]) if len(sys.argv) > 3 else 420
log = (run / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
labels = {int(n): text for n, text in re.findall(r'WEAR shot (\d+) ([^"]+)"', log)}
shots = sorted((p for p in run.iterdir() if re.fullmatch(r'\d+\.(jpe?g|tga)', p.name, re.I)), key=lambda p: int(p.stem))
font = ImageFont.truetype('arial.ttf', 17)
cells = []
for k, path in enumerate(shots, 1):
    if k not in labels:
        continue
    image = Image.open(path).convert('RGB')
    w, h = image.size
    image = image.crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
    image = image.resize((int(height * image.width / image.height), height), Image.LANCZOS)
    draw = ImageDraw.Draw(image)
    draw.text((7, 5), labels[k], font=font, fill=(0, 0, 0))
    draw.text((6, 4), labels[k], font=font, fill=(255, 255, 255))
    cells.append(image)
if cells:
    across = max(1, 2000 // cells[0].width)
    rows = -(-len(cells) // across)
    sheet = Image.new('RGB', (across * cells[0].width, rows * height))
    for k, cell in enumerate(cells):
        sheet.paste(cell, (k % across * cell.width, k // across * height))
    sheet.save(run / 'sheet.png')
    print(run / 'sheet.png', sheet.size)
for line in re.findall(r'"([^"]*WEAR (?!shot)[^"]*)"', log):
    print(line)
