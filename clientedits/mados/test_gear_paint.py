"""python test_gear_paint.py <Mados source root>

Builds test_gear_paint.cpp with the client's own GearPaint.cpp and zlib, and runs it: packing, damaged data,
the palette, and that paint covers armor and never skin or face. No client or realm needed.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
zlib = root / "ThirdParty" / "zlib"
units = ["adler32", "compress", "crc32", "deflate", "inffast", "inflate", "inftrees", "trees", "uncompr", "zutil"]
with tempfile.TemporaryDirectory(prefix="gear-paint-") as out:
    files = " ".join(f'"{f}"' for f in [here / "test_gear_paint.cpp", root / "WoW/Common/ComponentCore/GearPaint.cpp", *(zlib / f"{u}.c" for u in units)])
    batch = Path(out) / "build.cmd"
    batch.write_text(
        "@echo off\r\n"
        'call "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\r\n'
        f'cd /d "{out}"\r\n'
        f'cl /nologo /O2 /EHsc /std:c++20 /D_CRT_SECURE_NO_WARNINGS /I"{root}" /I"{zlib}" {files} /Fe:test.exe >build.log || (type build.log & exit /b 1)\r\n'
        ".\\test.exe\r\n", encoding="ascii")
    sys.exit(subprocess.run(["cmd", "/c", str(batch)]).returncode)
