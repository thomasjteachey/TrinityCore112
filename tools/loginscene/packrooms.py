"""python packrooms.py <staged folder holding Interface\\> <out.MPQ>

A test archive of staged art, for a self-test profile's own Data folder: the client reads nothing that is not in an
archive. Packed by smpq on the server, in a temporary folder that is removed again; nothing is published.
"""
import io
from pathlib import Path
import subprocess
import sys
import tarfile

PLINK = [r"C:\Program Files\PuTTY\plink.exe", "-agent", "-batch", "brokilodeluxe@192.168.1.226"]
PACK = """set -e; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT; cd "$d"; tar xf - ; \
find Interface -type f -print0 | xargs -0 smpq -q -c -M 1 pack.MPQ >&2; smpq -l pack.MPQ >&2; cat pack.MPQ"""


def main():
    staged, out = Path(sys.argv[1]), Path(sys.argv[2])
    files = sorted(p for p in (staged / "Interface").rglob("*") if p.is_file() and "_preview" not in p.parts)
    tar = io.BytesIO()
    with tarfile.open(fileobj=tar, mode="w") as pack:
        for file in files:
            pack.add(file, file.relative_to(staged).as_posix())
    done = subprocess.run(PLINK + [PACK], input=tar.getvalue(), capture_output=True)
    listed = done.stderr.decode(errors="replace")
    assert done.returncode == 0 and done.stdout[:4] == b"MPQ\x1a", listed
    assert done.stdout[12:14] == b"\0\0", "not an archive of the first format"
    missing = [f for f in files if f.name not in listed]
    assert not missing, f"not in the archive: {missing}"
    out.write_bytes(done.stdout)
    print(out, len(done.stdout) // 1024, "KB,", len(files), "files")


main()
