"""python split_run.py <qa run folder of a joined run> : a folder for each part in it, part_<name>, with that part's pictures (numbered
from 01) and its part of the log, so that every GIF maker and report reads it like a run of its own (join_scenarios.py)."""

from pathlib import Path
import re
import shutil
import sys


def main():
    run = Path(sys.argv[1])
    lines = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace").splitlines()
    lines = lines[max(i for i, line in enumerate(lines) if " JOIN part 1 " in line):]       # the saved log holds earlier runs too
    pictures = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga|png)", p.name, re.I)), key=lambda p: int(p.stem))
    parts = []
    for line in lines:
        if part := re.search(r" JOIN part \d+ (\w+)", line):
            parts.append((part[1], [], []))
        elif picture := re.search(r" JOIN picture (\d+)", line):
            parts[-1][2].append(int(picture[1]))
        parts[-1][1].append(line)
    asked = sum(len(numbers) for _, _, numbers in parts)
    if asked != len(pictures):
        print(f"CHECK: {asked} pictures were taken and {len(pictures)} are here: they may be off by some")
    for name, log, numbers in parts:
        folder = run / f"part_{name}"
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        (folder / "MadosSelfTestLog.lua").write_text("MadosSelfTestLog = {\n" + "\n".join(log) + "\n}\n", encoding="utf-8")
        for count, number in enumerate((n for n in numbers if n <= len(pictures)), 1):
            source = pictures[number - 1]
            shutil.copy2(source, folder / f"{count:02d}{source.suffix}")
        print(f"{folder}: {len(numbers)} pictures, {sum('CHECK ok' in line for line in log)} ok, {sum('CHECK FAIL' in line for line in log)} failed")


if __name__ == "__main__":
    main()
