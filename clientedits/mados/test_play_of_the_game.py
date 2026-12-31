"""Run python test_play_of_the_game.py <Mados source root> [scratch folder].

Claude POTG: builds the server's choice of the play and its clip writer (src/server/game/Battlegrounds/BattlegroundPlay
Score.cpp and BattlegroundPlayClip.cpp) with the client's reader (PlayOfTheGameClip.h) and runs them on made-up matches
(about 15 s in all): which play wins, what a clip holds, that no real GUID and no packet of the player's own is in it,
the card and the pieces, broken data. Then an optimised build says how long cutting and packing a clip of a full match
takes. No game needed.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
# /RTC1 and the checked iterators: a read past the end of a packet has to show here, not on a server.
BUILDS = {"test": "/Od /RTC1 /MDd", "cost": "/O2 /MD /DNDEBUG"}


def build(name, sources, zlib, includes, scratch):
    folder = scratch / name
    folder.mkdir(parents=True, exist_ok=True)
    exe = folder / "test_play_of_the_game.exe"
    objects = folder / "zlib"
    objects.mkdir(exist_ok=True)
    common = "/nologo /MP2 %s /DNOMINMAX %s" % (BUILDS[name], " ".join('/I"%s"' % i for i in includes))
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    # zlib is not ours: its warnings are left out.
    for step, (flags, files) in enumerate((('/c /W0 /D_CRT_NONSTDC_NO_DEPRECATE /Fo"%s\\\\"' % objects, zlib),
                                           ('/W4 /EHsc /std:c++20 /Fo"%s\\\\" /Fe"%s" "%s\\*.obj"' % (folder, exe, objects), sources))):
        rsp = folder / ("%d.rsp" % step)
        rsp.write_text("%s %s %s\n" % (common, flags, " ".join('"%s"' % f for f in files)), encoding="ascii")
        lines += ['cl @"%s"' % rsp, "if errorlevel 1 exit /b 1"]
    bat = folder / "build.bat"
    bat.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    run = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    output = (run.stdout + run.stderr).splitlines()
    wrong = [line for line in output if "error" in line or "fatal" in line]
    return exe if not run.returncode else None, wrong[:40] or [line for line in output if "warning" in line] or (output[-20:] if run.returncode else [])


def main():
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="potg-test-")).resolve()
    here = Path(__file__).resolve()
    server = here.parents[2] / "src/server/game/Battlegrounds"
    zlib = here.parents[2] / "dep/zlib"
    sources = [here.with_name("test_play_of_the_game.cpp"), server / "BattlegroundPlayScore.cpp", server / "BattlegroundPlayClip.cpp"]
    packers = [zlib / (name + ".c") for name in "adler32 compress crc32 deflate inffast inflate inftrees trees uncompr zutil".split()]
    includes = [server, root / "WoW/Source/Object/ObjectClient", zlib]
    with ThreadPoolExecutor(2) as pool:
        built = dict(zip(BUILDS, pool.map(lambda name: build(name, sources, packers, includes, scratch), BUILDS)))
    for name, (exe, lines) in built.items():
        print("\n".join("%s: %s" % (name, line) for line in lines) or "%s: built without a warning" % name)
        if not exe:
            return 1
    test = subprocess.run([str(built["test"][0])], capture_output=True, text=True, errors="replace")
    print(test.stdout + test.stderr)
    print(subprocess.run([str(built["cost"][0]), "cost"], capture_output=True, text=True, errors="replace").stdout)
    return test.returncode


if __name__ == "__main__":
    sys.exit(main())
