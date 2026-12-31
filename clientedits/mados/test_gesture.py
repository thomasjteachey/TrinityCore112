"""Run python test_gesture.py <Mados source root> --models <folder> [--only text] [--sheet out.png] [--gif out.gif] [--scratch folder].

Claude GESTURE: builds test_gesture.cpp against the client's own CM2Gesture (Engine/Source/Model2) with MSVC and checks
/fart's pose on every extracted character model in the folder (the ones test_cloth.py uses). No client needed.
--only     models whose name has this in it (comma separated)
--sheet    a picture of each of them through the emote, from the side (over --camera degrees)
--gif      the same, moving
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile

import test_cloth as cloth

TIMES = [0, 300, 700, 950, 1100, 1300, 1600, 1850, 2150, 2500, 2850, 3200]


def build(root, scratch):
    here = Path(__file__).parent
    sources = [here / "test_gesture.cpp", root / "Engine/Source/Model2/M2Gesture.cpp"]
    sources += [p for p in (root / "Engine/Source/Tempest" / (n + ".cpp") for n in cloth.MATHS) if p.exists()]
    exe = scratch / "test_gesture.exe"
    rsp = scratch / "gesture.rsp"
    rsp.write_text('/nologo /MP4 /EHsc /std:c++17 /O2 /W0 /DNOMINMAX /I"%s" /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
                   % (root, here, scratch, exe, " ".join('"%s"' % s for s in sources)), encoding="ascii")
    bat = scratch / "gesture.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (cloth.VCVARS, rsp), encoding="ascii")
    done = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if done.returncode:
        sys.exit("\n".join(l for l in (done.stdout + done.stderr).splitlines() if "error" in l or "LNK" in l)[:4000] or done.stdout[-3000:])
    return exe


def sheet(exe, scratch, model, poses, times, width, height, camera):
    from PIL import Image
    raw = scratch / (model.stem + ".rgb")
    subprocess.run([str(exe), "sheet", str(model), str(model.with_name(model.stem + "00.skin")), str(poses), str(raw), str(width), str(height),
                    str(camera), ",".join(map(str, times))], check=True)
    return Image.frombytes("RGB", (width * len(times), height), raw.read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root")
    parser.add_argument("--models", required=True)
    parser.add_argument("--only")
    parser.add_argument("--sheet")
    parser.add_argument("--gif")
    parser.add_argument("--camera", default="-60")
    parser.add_argument("--scratch")
    args = parser.parse_args()
    scratch = Path(args.scratch or tempfile.mkdtemp(prefix="gesture-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    # Only the pictures need the mesh; the check needs the skeleton alone.
    drawn = args.sheet or args.gif
    models = [m.resolve() for m in sorted(Path(args.models).glob("*.M2")) if not drawn or m.with_name(m.stem + "00.skin").exists()]
    if args.only:
        models = [m for m in models if any(o in m.stem for o in args.only.split(","))]
    if not models:
        print("no models to test")
        return 1
    # Reading a model's animation in Python is slow: once per model, then kept in the scratch folder.
    wanted = "import sys; sys.path.insert(0, sys.argv[1]); import test_cloth as c; from pathlib import Path; print(c.poses(Path(sys.argv[2]), Path(sys.argv[3])))"
    with ThreadPoolExecutor(4) as pool:
        building = pool.submit(build, Path(args.root).resolve(), scratch)
        reads = list(pool.map(lambda m: subprocess.run([sys.executable, "-c", wanted, str(Path(__file__).parent), str(m), str(scratch)],
                                                       capture_output=True, text=True), models))
        exe = building.result()
    for model, read in zip(models, reads):
        if read.returncode:
            print("%s: no poses: %s" % (model.name, read.stderr.strip().splitlines()[-1]))
    pairs = [(m, Path(r.stdout.strip())) for m, r in zip(models, reads) if not r.returncode]
    failed = len(pairs) != len(models)
    done = subprocess.run([str(exe), "check"] + [str(x) for pair in pairs for x in pair], capture_output=True, text=True)
    print(done.stdout, end="")
    failed |= done.returncode != 0
    if args.sheet or args.gif:
        from PIL import Image
        times = TIMES if args.sheet else list(range(0, 3600, 50))
        with ThreadPoolExecutor(4) as pool:
            rows = list(pool.map(lambda p: sheet(exe, scratch, p[0], p[1], times, 170, 210, args.camera), pairs))
        if args.sheet:
            whole = Image.new("RGB", (rows[0].width, 210 * len(rows)))
            for i, row in enumerate(rows):
                whole.paste(row, (0, 210 * i))
            whole.save(args.sheet)
        else:
            frames = []
            for f in range(len(times)):
                frame = Image.new("RGB", (170 * len(rows), 210))
                for i, row in enumerate(rows):
                    frame.paste(row.crop((170 * f, 0, 170 * f + 170, 210)), (170 * i, 0))
                frames.append(frame)
            frames[0].save(args.gif, save_all=True, append_images=frames[1:], duration=50, loop=0)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
