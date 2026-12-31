"""python make_blood_spray_gif.py <qa run folder of blood_spray.lua> <out.gif> [--who human,draenei] [--crop x0,y0,x1,y1] [--height 330]

Blood spray for the owner: a hit, a crit, and the crit again three times slower, one column for each kind of blood.
--crop is in parts of the picture. The client takes its pictures when it can: each moment shows the last one before it.
"""
import argparse
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

LABELS = {'human': 'Human', 'human other side': 'Human', 'draenei': 'Draenei', 'forsaken': 'Forsaken'}


def bursts(run):
    log = (run / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
    log = log[max(log.rfind('in world, '), 0):]            # the saved log holds earlier runs too
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r'\d+\.(jpe?g|tga)', p.name, re.I)), key=lambda p: int(p.stem))
    found, now, start = {}, None, 0.0
    for at, name, shot in re.findall(r'([\d.]+) SPRAY (?:burst (.+?) from shot \d+|shot (\d+) )', log):
        if name:
            now, start = found.setdefault(name, []), float(at)
        elif now is not None and float(at) - start < 12 and int(shot) <= len(shots):
            now.append((float(at) - start, shots[int(shot) - 1]))
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('run', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--who', default='human,draenei')
    parser.add_argument('--crop', default='0.18,0.08,0.82,0.92')
    parser.add_argument('--height', type=int, default=330)
    args = parser.parse_args()
    crop, taken, font = [float(v) for v in args.crop.split(',')], bursts(args.run), ImageFont.truetype('arial.ttf', 18)
    for name, pictures in taken.items():
        gaps = [b[0] - a[0] for a, b in zip(pictures, pictures[1:])] or [0]
        print(f'{name}: {len(pictures)} pictures, {1000 * sum(gaps) / len(gaps):.0f} ms apart, {1000 * max(gaps):.0f} at most')
    cache = {}

    def cell(who, what, moment, note):
        pictures = taken[f'{who} {what}']
        shot = next((s for t, s in reversed(pictures) if t <= moment), pictures[0][1])
        if (shot, note) not in cache:
            image = Image.open(shot).convert('RGB')
            w, h = image.size
            image = image.crop((int(w * crop[0]), int(h * crop[1]), int(w * crop[2]), int(h * crop[3])))
            image = image.resize((int(args.height * image.width / image.height), args.height), Image.LANCZOS)
            draw = ImageDraw.Draw(image)
            text = f'{LABELS.get(who, who)}, {note}'
            draw.text((11, 9), text, font=font, fill=(0, 0, 0))
            draw.text((10, 8), text, font=font, fill=(255, 255, 255))
            cache[shot, note] = image
        return cache[shot, note]

    who = args.who.split(',')
    moments = [('hit', 0.2 + i * 0.04, 'a hit') for i in range(40)] + [('crit', 0.2 + i * 0.04, 'a crit') for i in range(50)] \
        + [('crit', 0.45 + i * 0.0133, 'a crit, slow') for i in range(75)]
    frames = []
    for what, moment, note in moments:
        cells = [cell(one, what, moment, note) for one in who]
        frame = Image.new('RGB', (sum(c.width for c in cells) + 4 * (len(cells) - 1), args.height), (20, 20, 20))
        x = 0
        for c in cells:
            frame.paste(c, (x, 0))
            x += c.width + 4
        frames.append(frame)
    palette = frames[len(frames) // 2].quantize(255, method=Image.MEDIANCUT)
    frames = [f.quantize(palette=palette, dither=Image.NONE) for f in frames]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(args.out, save_all=True, append_images=frames[1:], duration=40, loop=0, optimize=False)
    print(f'{args.out}: {len(frames)} frames, {args.out.stat().st_size / 1e6:.1f} MB')


if __name__ == '__main__':
    main()
