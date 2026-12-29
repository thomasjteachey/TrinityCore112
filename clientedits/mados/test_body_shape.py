"""Run python test_body_shape.py <Mados source root> --models <folder> [--scratch folder] [--picture Model out.png geosets ...].

Claude SOFT: builds test_body_shape.cpp against the client's own M2SoftRig and CM2Soft (Engine/Source/Model2) with MSVC and
checks every playable race's model in the folder (the ones test_cloth.py uses). No client needed.
Also that hair, braids, horns and a cape's clasp lie on a grown chest and not in it, in the poses the client goes by.
test_body_shape.exe hair <model> <skin> <name in the game> <file of test_cloth.poses> measures it by hairdo, still and
running, with the hair loose and not.
--picture  <model.M2> <out.png> <geosets, comma separated>: that model as a plain dummy at 0, half and full, two views.
--stand    the pictures in the pose of its Stand animation, which can tip the body a good deal, not as it was modelled.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import test_cloth as cloth


def build(root, scratch):
    here = Path(__file__).parent
    sources = [here / "test_body_shape.cpp"] + [root / "Engine/Source/Model2" / n for n in ("M2Cloth.cpp", "M2ClothRig.cpp", "M2Soft.cpp")]
    sources += [p for p in (root / "Engine/Source/Tempest" / (n + ".cpp") for n in cloth.MATHS) if p.exists()]
    exe = scratch / "test_body_shape.exe"
    rsp = scratch / "body.rsp"
    rsp.write_text('/nologo /MP4 /EHsc /std:c++17 /O2 /W0 /DNOMINMAX /I"%s" /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
                   % (root, here, scratch, exe, " ".join('"%s"' % s for s in sources)), encoding="ascii")
    bat = scratch / "body.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (cloth.VCVARS, rsp), encoding="ascii")
    done = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if done.returncode:
        sys.exit("\n".join(l for l in (done.stdout + done.stderr).splitlines() if "error" in l or "LNK" in l)[:4000] or done.stdout[-3000:])
    return exe


def game_name(model):
    race, sex = re.search(r"__(\w+?)(Female|Male)x?$", model.stem).groups()
    return "Character\\%s\\%s\\%s%s.M2" % (race, sex, race, sex)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root")
    parser.add_argument("--models")
    parser.add_argument("--scratch")
    parser.add_argument("--picture", nargs=3, action="append", default=[])
    parser.add_argument("--stand", action="store_true")
    args = parser.parse_args()
    scratch = Path(args.scratch or tempfile.mkdtemp(prefix="body-shape-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    exe = build(Path(args.root).resolve(), scratch)
    jobs = []
    if args.models:
        for model in sorted(Path(args.models).glob("*.M2")):
            skin = model.with_name(model.stem + "00.skin")
            if skin.exists() and "Gnome" not in model.stem:
                jobs.append([str(model), str(skin), game_name(model)])
    failed = 0
    with ThreadPoolExecutor(4) as pool:
        parts = [sum(jobs[i::4], []) for i in range(4) if jobs[i::4]]
        for done in pool.map(lambda part: subprocess.run([str(exe), "models"] + part, capture_output=True, text=True), parts):
            print(done.stdout, end="")
            failed |= done.returncode != 0
        list(pool.map(lambda one: picture(exe, scratch, *one, stand=args.stand), args.picture))
    return failed


def picture(exe, scratch, model, out, geosets, width=260, height=300, stand=False):
    from PIL import Image
    model = Path(model).resolve()
    raw = scratch / (Path(out).stem + ".rgb")
    subprocess.run([str(exe), "picture", str(model), str(model.with_name(model.stem + "00.skin")), game_name(model),
                    str(raw), str(width), str(height), geosets] + ([str(cloth.poses(model, scratch))] if stand else []), check=True)
    Image.frombytes("RGB", (width * 6, height), raw.read_bytes()).save(out)


if __name__ == "__main__":
    sys.exit(main())
