"""Run python test_loose_items.py <Mados source root> [scratch folder].

Claude LOOSE: builds test_loose_items.cpp against the client's own CM2LooseItem (Engine/Source/Model2/M2LooseItem.cpp)
and its vector maths with MSVC, and runs it (about 20 s in all). No client needed: made-up swords, staffs and shields
drop on flat ground, slopes, stairs and beside ledges and walls, fly with a thrown unit and are shoved again.
"""

from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
# What M2LooseItem.cpp links against: the vector and matrix classes, nothing of the engine.
MATHS = ["C2Vector", "C3Vector", "C4Vector", "C33Matrix", "C34Matrix", "C44Matrix", "C4Quaternion", "CImVector", "CMath"]


def main():
    root = Path(sys.argv[1]).resolve()
    scratch = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="loose-items-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    sources = [Path(__file__).with_name("test_loose_items.cpp"), root / "Engine/Source/Model2/M2LooseItem.cpp"]
    sources += [root / "Engine/Source/Tempest" / (name + ".cpp") for name in MATHS]
    sources = [source for source in sources if source.exists()]
    exe = scratch / "test_loose_items.exe"
    rsp = scratch / "test_loose_items.rsp"
    rsp.write_text(
        '/nologo /MP2 /EHsc /std:c++17 /O2 /W3 /DNOMINMAX /I"%s" /Fo"%s\\\\" /Fe"%s" %s\n'
        % (root, scratch, exe, " ".join('"%s"' % source for source in sources)),
        encoding="ascii",
    )
    bat = scratch / "test_loose_items.bat"
    bat.write_text('@echo off\r\ncall "%s" >nul\r\ncl @"%s"\r\nexit /b %%errorlevel%%\r\n' % (VCVARS, rsp), encoding="ascii")
    build = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    lines = (build.stdout + build.stderr).splitlines()
    if build.returncode:
        print("\n".join([line for line in lines if "error" in line or "fatal" in line][:40]) or build.stdout[-3000:])
        return 1
    print("\n".join(line for line in lines if "LooseItem" in line and "warning" in line))
    test = subprocess.run([str(exe)], capture_output=True, text=True, errors="replace")
    print(test.stdout + test.stderr)
    return test.returncode


if __name__ == "__main__":
    sys.exit(main())
