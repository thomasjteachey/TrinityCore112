"""Prepare the published Alt World archive for the Remastered client."""

import argparse
import shutil
import struct
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "arenas"))
for parent in REPO.parents:
    toolkit = parent / "tools" / "worldterrain"
    if (toolkit / "mpqx.py").is_file():
        sys.path.insert(0, str(toolkit))
        break

from mpqwrite import Storm
from mpqx import MPQX

LIGHT = r"DBFilesClient\Light.dbc"
ARCHIVE = "patch-Y.MPQ"
HEADER = struct.Struct("<4sIIII")
ROW = struct.Struct("<15I")


def light_rows(archive_path):
    archive = MPQX(archive_path)
    try:
        data = archive.read(LIGHT)
    finally:
        archive.f.close()
    if not data or len(data) < HEADER.size:
        raise ValueError(f"Missing {LIGHT} in {archive_path}")
    magic, count, fields, row_size, strings = HEADER.unpack_from(data)
    if (magic, fields, row_size, strings) != (b"WDBC", 15, ROW.size, 1):
        raise ValueError(f"Unexpected Light.dbc format in {archive_path}")
    if len(data) != HEADER.size + count * ROW.size + strings or data[-1:] != b"\0":
        raise ValueError(f"Invalid Light.dbc size or string block in {archive_path}")
    rows = {row[0]: row for row in ROW.iter_unpack(data[HEADER.size:-1])}
    if len(rows) != count:
        raise ValueError(f"Duplicate Light.dbc IDs in {archive_path}")
    return rows


def merge_light(alt, baseline, current):
    merged = alt.copy()
    # Apply Remastered's changes since the shared baseline while retaining Alt World's edits.
    for row_id in sorted(baseline.keys() | current.keys()):
        before = baseline.get(row_id)
        after = current.get(row_id)
        if before == after:
            continue
        if merged.get(row_id) not in (before, after):
            raise ValueError(f"Alt World and Remastered both changed Light.dbc ID {row_id}")
        if after is None:
            merged.pop(row_id, None)
        else:
            merged[row_id] = after
    return merged


def prepare(source, baseline, current, output):
    if output.exists():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as scratch:
        staged = Path(scratch) / ARCHIVE
        with ZipFile(source) as published:
            with published.open(ARCHIVE) as original, staged.open("xb") as copy:
                shutil.copyfileobj(original, copy)
        alt = light_rows(staged)
        merged = merge_light(alt, light_rows(baseline), light_rows(current))
        if merged != alt:
            light = Path(scratch) / "Light.dbc"
            light.write_bytes(HEADER.pack(b"WDBC", len(merged), 15, ROW.size, 1)
                              + b"".join(ROW.pack(*row) for row in merged.values()) + b"\0")
            storm = Storm()
            storm.detect_path_width()
            handle = storm.open(str(staged))
            try:
                storm.add(handle, str(light), LIGHT)
            finally:
                storm.close(handle)
            if light_rows(staged) != merged:
                raise ValueError("Light.dbc did not round-trip through the MPQ")
        staged.rename(output)
    print(f"Prepared {output} with {len(merged)} Light.dbc rows")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Published world-terrain.zip")
    parser.add_argument("baseline", type=Path, help="MPQ with Light.dbc before Remastered changes")
    parser.add_argument("current", type=Path, help="MPQ with the current Remastered Light.dbc")
    parser.add_argument("output", type=Path, help="Destination for the prepared patch-Y.MPQ")
    args = parser.parse_args()
    prepare(args.source, args.baseline, args.current, args.output)


if __name__ == "__main__":
    main()
