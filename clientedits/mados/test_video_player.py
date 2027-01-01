"""The hidden YouTube player of the arena screen, built on its own and run against YouTube itself.

    python test_video_player.py <centurion-mados checkout> [video id] [folder to keep]

Without a video id only the reading of addresses is tested, offline. With one it asks for the length and title, plays
the video almost silently for a few seconds and writes picture.bmp into the folder. Under a minute.
"""
from pathlib import Path
from subprocess import run
from tempfile import mkdtemp
import sys

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"


def main(root, video=None, keep=None):
    work = Path(keep or mkdtemp(prefix="videoplayer-")).resolve()
    work.mkdir(parents=True, exist_ok=True)
    test = Path(__file__).with_name("test_video_player.cpp")
    (work / "build.cmd").write_text(
        f'@call "{VCVARS}" >nul\n@cl /nologo /MD /O2 /W3 /EHsc /std:c++17 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS '
        f'/DWINRT_LEAN_AND_MEAN /I"{root}" "{test}" "{root}\\WoW\\Source\\WorldClient\\VideoPlayer.cpp" /Fe:test.exe '
        f'/link /LIBPATH:"{root}\\ThirdParty\\WebView2\\x64" WebView2LoaderStatic.lib ole32.lib oleaut32.lib shlwapi.lib user32.lib advapi32.lib version.lib\n')
    run(["cmd", "/c", str(work / "build.cmd")], cwd=work, check=True)
    print("built in", work)
    return run([str(work / "test.exe")] + ([video] if video else []), cwd=work).returncode


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]).resolve(), *sys.argv[2:4]))
