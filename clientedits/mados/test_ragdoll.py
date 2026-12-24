"""Run python test_ragdoll.py <Mados source root> [scratch folder].

Claude RAGDOLL: builds test_ragdoll.cpp against the client's own CM2Ragdoll (Engine/Source/Model2/M2Ragdoll.cpp) and
its vector maths with MSVC, and runs it. No client needed: a made-up biped is dropped, thrown and left to rest.
"""

from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
# What M2Ragdoll.cpp links against: the vector and matrix classes, nothing of the engine.
MATHS = ["C2Vector", "C3Vector", "C4Vector", "C33Matrix", "C34Matrix", "C44Matrix", "C4Quaternion", "CImVector", "CMath"]


def main():
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="ragdoll-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    sources = [Path(__file__).with_name("test_ragdoll.cpp"), root / "Engine/Source/Model2/M2Ragdoll.cpp"]
    sources += [root / "Engine/Source/Tempest" / (name + ".cpp") for name in MATHS]
    sources = [source for source in sources if source.exists()]
    rsp = scratch / "test_ragdoll.rsp"
    rsp.write_text(
        '/nologo /EHsc /std:c++17 /O2 /W0 /DNOMINMAX /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
        % (root, scratch, scratch / "test_ragdoll.exe", " ".join('"%s"' % source for source in sources)),
        encoding="ascii",
    )
    bat = scratch / "test_ragdoll.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (VCVARS, rsp), encoding="ascii")
    build = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    if build.returncode:
        lines = [line for line in (build.stdout + build.stderr).splitlines() if "error" in line or "fatal" in line]
        print("\n".join(lines[:40]) or build.stdout[-3000:])
        return 1
    test = subprocess.run([str(scratch / "test_ragdoll.exe")], capture_output=True, text=True, errors="replace")
    print(test.stdout + test.stderr)
    return test.returncode


if __name__ == "__main__":
    sys.exit(main())
