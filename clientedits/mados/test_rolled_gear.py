"""python test_rolled_gear.py [Mados source root]

Builds test_rolled_gear.cpp with the table both sides share and runs it: Nick's own examples, the shares of his
table, no roll that breaks a rule. With a client root it also checks that the client's copy is the server's.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
table = here.parents[1] / "src/server/game/Miscellaneous/RolledGearTable.h"
if len(sys.argv) > 1:
    other = Path(sys.argv[1]) / "WoW/Source/Object/RolledGearTable.h"
    if other.read_bytes().replace(b"\r\n", b"\n") != table.read_bytes().replace(b"\r\n", b"\n"):
        sys.exit("FAILED: the client's RolledGearTable.h is not the server's")
    print("the two tables are the same")
with tempfile.TemporaryDirectory(prefix="rolled-gear-") as out:
    batch = Path(out) / "build.cmd"
    batch.write_text(
        "@echo off\r\n"
        'call "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\r\n'
        f'cd /d "{out}"\r\n'
        f'cl /nologo /O2 /W4 /EHsc /std:c++17 /D_CRT_SECURE_NO_WARNINGS /I"{table.parent}" "{here / "test_rolled_gear.cpp"}" /Fe:test.exe >build.log || (type build.log & exit /b 1)\r\n'
        "findstr /i warning build.log\r\n"
        ".\\test.exe\r\n", encoding="ascii")
    sys.exit(subprocess.run(["cmd", "/c", str(batch)]).returncode)
