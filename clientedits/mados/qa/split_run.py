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
    taken = [p.stat().st_mtime for p in pictures]
    parts, asked = [], []
    for line in lines:
        if part := re.search(r" JOIN part \d+ (\w+)", line):
            parts.append((part[1], [], []))
        elif picture := re.search(r"([\d.]+) JOIN picture \d+", line):
            asked.append(float(picture[1]))
            parts[-1][2].append(asked[-1])
        parts[-1][1].append(line)
    # The client drops a picture when two are asked for at almost the same moment, so they are matched by time and not counted.
    # The two clocks: the difference with which the most pictures lie where one was asked for.
    near = lambda time, times: min(abs(time - other) for other in times)
    differences = {first - time for first in taken[:4] for time in asked[:8]}
    clock = max(differences, key=lambda d: sum(near(time - d, asked) < 0.1 for time in taken), default=0)
    for name, log, times in parts:
        folder = run / f"part_{name}"
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        (folder / "MadosSelfTestLog.lua").write_text("MadosSelfTestLog = {\n" + "\n".join(log) + "\n}\n", encoding="utf-8")
        missing = 0
        for count, time in enumerate(times, 1):
            at = min(range(len(taken)), key=lambda n: abs(taken[n] - clock - time))
            missing += abs(taken[at] - clock - time) > 0.5
            shutil.copy2(pictures[at], folder / f"{count:02d}{pictures[at].suffix}")
        print(f"{folder}: {len(times)} pictures{f' ({missing} of them missing, the nearest one instead)' if missing else ''}, "
              f"{sum('CHECK ok' in line for line in log)} ok, {sum('CHECK FAIL' in line for line in log)} failed")


if __name__ == "__main__":
    main()
