"""python match_music_report.py <run folder of match_music.lua>: the timeline and the verdict. Exit 0 = every check passed."""

from pathlib import Path
import re
import sys


def lines(run):
    """[(seconds, text)] of the last run in the saved log."""
    text = (Path(run) / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    text = text[max(text.rfind("|SOUND|") - 12, 0):]
    return [(float(at), what.replace('\\"', '"').replace("\\\\", "\\")) for at, what in re.findall(r"MM\|([\d.]+)\|(.*?)\",? *(?:-- \[\d+\])?\r?\n", text)]


def main():
    log = lines(sys.argv[1])
    for at, what in log:
        if not re.match(r"SCORE|CLOCK|CHECK|FILM", what):
            print(f"  {at:6.1f} s  {what.replace('|', '  ')}")
    checks = [what for _, what in log if what.startswith("CHECK")]
    print("\n".join(checks))
    bad = [what for _, what in log if re.match("CHECK FAIL|LUA ERROR", what)]
    done = any(what == "QUIT|done" for _, what in log)
    print(f"== match music: {len(checks) - len([c for c in checks if 'FAIL' in c])} ok, {len(bad)} bad, {'finished' if done else 'NOT FINISHED'}  [{sys.argv[1]}]")
    return 0 if done and checks and not bad else 1


if __name__ == "__main__":
    sys.exit(main())
