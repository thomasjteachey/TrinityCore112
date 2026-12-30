"""Run python test_play_of_the_game.py <Mados source root> [scratch folder].

Claude POTG: builds the server's choice of the play and its clip writer (src/server/game/Battlegrounds/BattlegroundPlay
Score.cpp and BattlegroundPlayClip.cpp) with the client's reader (PlayOfTheGameClip.h) and runs them on made-up matches
(about 10 s in all): which play wins, what a clip holds, that no real GUID is in it, broken data. No game needed.
"""

from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"


def main():
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="potg-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    server = Path(__file__).resolve().parents[2] / "src/server/game/Battlegrounds"
    client = root / "WoW/Source/Object/ObjectClient"
    sources = [Path(__file__).resolve().with_name("test_play_of_the_game.cpp"), server / "BattlegroundPlayScore.cpp",
               server / "BattlegroundPlayClip.cpp"]
    exe = scratch / "test_play_of_the_game.exe"
    rsp = scratch / "test_play_of_the_game.rsp"
    # /RTC1 and the checked iterators: a read past the end of a packet has to show here, not on a server.
    rsp.write_text(
        '/nologo /MP2 /EHsc /std:c++20 /Od /RTC1 /MDd /W4 /DNOMINMAX /I"%s" /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
        % (server, client, scratch, exe, " ".join('"%s"' % source for source in sources)),
        encoding="ascii",
    )
    bat = scratch / "test_play_of_the_game.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (VCVARS, rsp), encoding="ascii")
    build = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    lines = (build.stdout + build.stderr).splitlines()
    if build.returncode:
        print("\n".join([line for line in lines if "error" in line or "fatal" in line][:40]) or build.stdout[-3000:])
        return 1
    print("\n".join(line for line in lines if "warning" in line))
    test = subprocess.run([str(exe)], capture_output=True, text=True, errors="replace")
    print(test.stdout + test.stderr)
    return test.returncode


if __name__ == "__main__":
    sys.exit(main())
