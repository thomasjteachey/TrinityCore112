"""Run python test_silly.py <Mados source root> --models <folder> [--only text] [--film out.gif | --sheet out.png] [--scratch folder].

Claude SILLY: builds test_silly.cpp against the client's own CM2Silly (Engine/Source/Model2) with MSVC and checks the silly
movement (wobble, silly run, silly fight) on extracted models (<name>.M2 beside <name>00.skin). No client needed.
--only     models whose name has this in it (comma separated)
--film     one row a model: wobble alone, then the four ways to run and fight, with the wobble
--sheet    the same as still pictures, a row a model and way
--modes    which columns: a comma list of <wobble><flail>:<style 0-3>
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile

import test_cloth as cloth

CLIPS = [0, 5, 17, 38]      # Stand, Run, Attack1H, Jump
WAYS = ["10:0", "11:0", "11:1", "11:2", "11:3"]
READ = """import sys; sys.path.insert(0, sys.argv[1]); import test_cloth as c; from pathlib import Path
c.CLIPS = [0, 5, 17, 38]
find = c.find
def near(m, clip):
    for other in (clip, 16, 4, 0):
        try: return find(m, other)
        except SystemExit: pass
c.find = near
print(c.poses(Path(sys.argv[2]), Path(sys.argv[3])))"""


def build(root, scratch):
    here = Path(__file__).parent
    sources = [here / "test_silly.cpp", root / "Engine/Source/Model2/M2Silly.cpp", root / "Engine/Source/Model2/M2Gesture.cpp"]
    sources += [p for p in (root / "Engine/Source/Tempest" / (n + ".cpp") for n in cloth.MATHS) if p.exists()]
    exe = scratch / "test_silly.exe"
    rsp = scratch / "silly.rsp"
    rsp.write_text('/nologo /MP4 /EHsc /std:c++17 /O2 /W0 /DNOMINMAX /I"%s" /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
                   % (root, here, scratch, exe, " ".join('"%s"' % s for s in sources)), encoding="ascii")
    bat = scratch / "silly.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (cloth.VCVARS, rsp), encoding="ascii")
    done = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if done.returncode:
        sys.exit("\n".join(l for l in (done.stdout + done.stderr).splitlines() if "error" in l or "LNK" in l)[:4000] or done.stdout[-3000:])
    return exe


def film(exe, scratch, model, poses, way, width, height, camera):
    from PIL import Image
    raw = scratch / ("%s-%s.rgb" % (model.stem, way.replace(":", "")))
    mode, style = way.split(":")
    biped = any(r in model.stem for r in ("Male", "Female"))
    subprocess.run([str(exe), "film", str(model), str(model.with_name(model.stem + "00.skin")), str(poses), str(raw), str(width), str(height),
                    str(camera), mode, style, str(int(biped))], check=True)
    data, size = raw.read_bytes(), width * height * 3
    raw.unlink()
    return [Image.frombytes("RGB", (width, height), data[i:i + size]) for i in range(0, len(data) - size + 1, size)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("root")
    parser.add_argument("--models", required=True, action="append")
    parser.add_argument("--only")
    parser.add_argument("--film")
    parser.add_argument("--sheet")
    parser.add_argument("--modes", default=",".join(WAYS))
    parser.add_argument("--camera", default="-60")
    parser.add_argument("--size", default="200x220")
    parser.add_argument("--scratch")
    args = parser.parse_args()
    scratch = Path(args.scratch or tempfile.mkdtemp(prefix="silly-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    drawn = args.film or args.sheet
    models = [m.resolve() for folder in args.models for m in sorted(Path(folder).glob("*.[mM]2")) if not drawn or m.with_name(m.stem + "00.skin").exists()]
    if args.only:
        models = [m for m in models if any(o in m.stem for o in args.only.split(","))]
    if not models:
        print("no models to test")
        return 1
    # Reading a model's animation in Python is slow: once per model, then kept in the scratch folder.
    with ThreadPoolExecutor(6) as pool:
        building = pool.submit(build, Path(args.root).resolve(), scratch)
        reads = list(pool.map(lambda m: subprocess.run([sys.executable, "-c", READ, str(Path(__file__).parent), str(m), str(scratch)],
                                                       capture_output=True, text=True), models))
        exe = building.result()
    for model, read in zip(models, reads):
        if read.returncode:
            print("%s: no poses: %s" % (model.name, read.stderr.strip().splitlines()[-1]))
    pairs = [(m, Path(r.stdout.strip().splitlines()[-1])) for m, r in zip(models, reads) if not r.returncode]
    failed = len(pairs) != len(models)
    done = subprocess.run([str(exe), "check"] + [str(x) for pair in pairs for x in pair], capture_output=True, text=True)
    print(done.stdout, end="")
    failed |= done.returncode != 0
    if drawn:
        from PIL import Image
        width, height = map(int, args.size.split("x"))
        ways = args.modes.split(",")
        with ThreadPoolExecutor(6) as pool:
            films = list(pool.map(lambda j: film(exe, scratch, j[0][0], j[0][1], j[1], width, height, args.camera), [(p, w) for p in pairs for w in ways]))
        frames = min(len(f) for f in films)
        if args.sheet:
            picks = list(range(10, frames, 7))
            whole = Image.new("RGB", (width * len(picks), height * len(films)))
            for r, f in enumerate(films):
                for c, p in enumerate(picks):
                    whole.paste(f[p], (width * c, height * r))
            whole.save(args.sheet)
        if args.film:
            out = []
            for i in range(frames):
                frame = Image.new("RGB", (width * len(ways), height * len(pairs)))
                for k, f in enumerate(films):
                    frame.paste(f[i], (width * (k % len(ways)), height * (k // len(ways))))
                out.append(frame.quantize(64))
            out[0].save(args.film, save_all=True, append_images=out[1:], duration=50, loop=0)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
