#!/usr/bin/env python3
"""The brush of the painter in the inns (client WorldClient/OilPaint.cpp), without the game.

    python test_oil_paint.py <client checkout> <out.png> <picture>[:x0,y0,x1,y1] [...]

Builds it (Visual Studio 2022), paints each picture, or that part of it, and puts it beside what it was made from.
"""
import os, subprocess, sys, tempfile
from PIL import Image
if len(sys.argv) < 4:
    sys.exit(__doc__)
here = os.path.dirname(os.path.abspath(__file__))
client, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
W, H = 720, 540
with tempfile.TemporaryDirectory() as tmp:
    vc = r'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
    with open(tmp + r'\b.bat', 'w') as f:
        f.write(f'@call "{vc}" >nul\n@cl /nologo /std:c++20 /O2 /EHsc /W4 /DNOMINMAX /I "{client}" "{here}\\test_oil_paint.cpp" '
                f'"{client}\\WoW\\Source\\WorldClient\\OilPaint.cpp" /Fe:t.exe\n')
    r = subprocess.run(['cmd', '/c', tmp + r'\b.bat'], cwd=tmp, capture_output=True, text=True)
    notes = [l for l in r.stdout.splitlines() if 'error' in l or 'warning' in l]
    print('\n'.join(notes) or 'built')
    if r.returncode:
        sys.exit(r.stdout[-1500:])
    rows = []
    for n, one in enumerate(sys.argv[3:]):
        name, _, part = one.rpartition(':') if ',' in one else (one, '', '')
        picture = Image.open(name).convert('RGBA')
        if part:
            picture = picture.crop([int(v) for v in part.split(',')])
        picture = picture.resize((W, H), Image.LANCZOS)
        open(tmp + r'\in.raw', 'wb').write(picture.tobytes('raw', 'BGRA'))
        r = subprocess.run([tmp + r'\t.exe', 'in.raw', str(W), str(H), str(7 + n), 'out.raw'], cwd=tmp, capture_output=True, text=True)
        print(one, r.stdout.strip(), r.returncode or '')
        rows.append((picture.convert('RGB'), Image.frombytes('RGBA', (W, H), open(tmp + r'\out.raw', 'rb').read(), 'raw', 'BGRA').convert('RGB')))
sheet = Image.new('RGB', (W * 2, H * len(rows)))
for n, (before, after) in enumerate(rows):
    sheet.paste(before, (0, n * H))
    sheet.paste(after, (W, n * H))
sheet.save(out)
