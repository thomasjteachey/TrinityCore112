"""Run python test_cloth.py <Mados source root> [--scratch folder] [--models folder] [--preview Model out.gif ...].

Claude CLOTH: builds test_cloth.cpp against the client's own M2ClothRig and CM2Cloth (Engine/Source/Model2) with MSVC and
runs it. No client needed: a made-up character runs, turns, jumps, is teleported and gets bad frame rates and wind.

--models   a folder of extracted character models (<name>.M2 beside <name>00.skin): builds and checks each one's rig.
--preview  <model.M2> <out.gif> <geosets, comma separated> [camera degrees]: that model through a run, a turn and a jump
           with the cloth off, at half and at full strength, side by side. Needs numpy, PIL and tools/mpqpy.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
MPQPY = r"C:\Projects\Gamedev\wow\tools\mpqpy"
MATHS = ["C2Vector", "C3Vector", "C4Vector", "C33Matrix", "C34Matrix", "C44Matrix", "C4Quaternion", "CImVector", "CMath"]
CLIPS = [0, 5, 38]          # Stand, Run, Jump


def build(root, scratch):
    sources = [Path(__file__).with_name("test_cloth.cpp"), root / "Engine/Source/Model2/M2Cloth.cpp", root / "Engine/Source/Model2/M2ClothRig.cpp", root / "Engine/Source/Model2/M2Soft.cpp"]
    sources += [root / "Engine/Source/Tempest" / (name + ".cpp") for name in MATHS]
    sources = [source for source in sources if source.exists()]
    rsp = scratch / "test_cloth.rsp"
    rsp.write_text(
        '/nologo /MP /EHsc /std:c++17 /O2 /W0 /DNOMINMAX /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
        % (root, scratch, scratch / "test_cloth.exe", " ".join('"%s"' % source for source in sources)),
        encoding="ascii",
    )
    bat = scratch / "test_cloth.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (VCVARS, rsp), encoding="ascii")
    done = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if done.returncode:
        lines = [line for line in (done.stdout + done.stderr).splitlines() if "error" in line or "fatal" in line]
        sys.exit("\n".join(lines[:40]) or done.stdout[-3000:])
    return scratch / "test_cloth.exe"


def poses(model, scratch):
    """The model's bones through CLIPS at 60 frames a second, as the preview reads them (cached: it is slow)."""
    out = scratch / (hashlib.md5(str(model).encode()).hexdigest()[:12] + ".poses")
    if out.exists():
        return out
    sys.path.insert(0, MPQPY)
    import numpy as np
    import render_m2_anim as r
    r.Model._triangles = lambda self, path: None
    m = r.Model(str(model))
    body, table = [], []
    for clip in CLIPS:
        si, length = find(m, clip)
        frames = max(2, int(length * 60 / 1000))
        for f in range(frames):
            body.append(m.pose(si, f * 1000.0 / 60).transpose(0, 2, 1).astype("<f4").tobytes())
        table += [clip, frames]
    out.write_bytes(struct.pack("<2I", len(CLIPS), len(m.bones)) + struct.pack("<%dI" % len(table), *table) + b"".join(body))
    return out


def find(m, clip):
    n, o = struct.unpack_from("<II", m.b, 0x1C)
    for i in range(n):
        aid, var, length = struct.unpack_from("<HHI", m.b, o + 64 * i)
        if aid == clip and var == 0:
            return i, length
    raise SystemExit("no animation %d" % clip)


def preview(exe, scratch, model, out, geosets, camera="160"):
    from PIL import Image, ImageDraw
    model = Path(model).resolve()
    skin = model.with_name(model.stem + "00.skin")
    width, height, strengths = 300, 400, ["0", "0.5", "1"]
    raw = scratch / (Path(out).stem + ".rgb")
    subprocess.run([str(exe), "preview", str(model), str(skin), str(poses(model, scratch)), str(raw), str(width), str(height), geosets, camera] + strengths, check=True)
    data = raw.read_bytes()
    size = width * len(strengths) * height * 3
    frames = []
    for at in range(0, len(data) - size + 1, size):
        image = Image.frombytes("RGB", (width * len(strengths), height), data[at:at + size])
        draw = ImageDraw.Draw(image)
        for i, label in enumerate(["off", "medium", "full"]):
            draw.text((width * i + 10, 8), label, fill=(240, 240, 240))
        frames.append(image.quantize(64))
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=50, loop=0)
    raw.unlink()
    print(out, len(frames), "frames")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root")
    parser.add_argument("--scratch")
    parser.add_argument("--models")
    parser.add_argument("--preview", nargs="+", action="append", default=[])
    args = parser.parse_args()
    scratch = Path(args.scratch or tempfile.mkdtemp(prefix="cloth-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    exe = build(Path(args.root).resolve(), scratch)
    failed = 0
    sys.stdout.reconfigure(line_buffering=True)
    if not args.preview:
        failed |= subprocess.run([str(exe)]).returncode
    if args.models:
        files = []
        for model in sorted(Path(args.models).glob("*.M2")):
            skin = model.with_name(model.stem + "00.skin")
            if skin.exists():
                files += [str(model), str(skin)]
        done = subprocess.run([str(exe), "models"] + files)
        print("models: exit code %d" % done.returncode)
        failed |= done.returncode != 0
    with ThreadPoolExecutor(4) as pool:
        for done in [pool.submit(preview, exe, scratch, *one) for one in args.preview]:
            done.result()
    return failed


if __name__ == "__main__":
    sys.exit(main())
