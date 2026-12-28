"""Run python test_swing_guard.py <Mados source root> [scratch folder].

Builds test_swing_guard.cpp against the client's own rules for melee swings
(WoW/Source/Object/ObjectClient/SwingGuardCore.h) with MSVC and runs it. No client needed.
"""

from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"


def main():
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="swing-guard-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    exe = scratch / "test_swing_guard.exe"
    bat = scratch / "test_swing_guard.bat"
    bat.write_text(
        '@echo off\r\ncall "%s" >nul\r\ncl /nologo /EHsc /std:c++17 /W4 /I"%s" /Fo"%s\\\\" /Fe"%s" "%s"\r\nexit /b %%errorlevel%%\r\n'
        % (VCVARS, root, scratch, exe, Path(__file__).with_name("test_swing_guard.cpp")), encoding="ascii")
    built = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if built.returncode:
        sys.exit(built.stdout + built.stderr)
    sys.exit(subprocess.run([str(exe)]).returncode)


if __name__ == "__main__":
    main()
