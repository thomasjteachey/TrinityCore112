"""python play_of_the_game_realm.py <realm.log> <match>...

What the realm wrote about the matches of play_of_the_game_run.sh, with Centurion.PlayOfTheGame.Measure = 1: that the
recording of each was thrown away, for the right reason, and what recording cost. The matches in the order they were
played. "CHECK ok/FAIL" lines are the verdict; exit code 1 if one failed.
"""

from pathlib import Path
import re
import sys

DECIDED, BROKEN = "the match is over", "the match was not decided"
MOST_MS = 1.0       # a tick, on average: the owner's limit for a full 15 against 15


def verdict(text, matches):
    said, bad = [], 0

    def check(good, what):
        nonlocal bad
        bad += not good
        said.append(f"CHECK {'ok' if good else 'FAIL'} realm: {what}")

    lines = list(dict.fromkeys(line.strip() for line in text.splitlines() if "Play of the Game" in line))
    gone = re.findall(r"map (\d+) instance (\d+): all that was recorded is thrown away, ([^.]*)\. Recorders left: (-?\d+)\.", "\n".join(lines))
    check(len(gone) == len(matches), f"{len(gone)} recordings were thrown away in {len(matches)} matches")
    for match, (area, instance, why, left) in zip(matches, gone):
        want = BROKEN if match == "cancel" else DECIDED
        check(why == want, f"{match}: map {area} instance {instance}, thrown away: {why}")
    check(bool(gone) and gone[-1][3] == "0", f"recorders left after the last match: {gone[-1][3] if gone else 'nothing was said'}")

    costs = {}
    for line in lines:
        found = re.search(r"Play of the Game (on|off), map (\d+) instance (\d+): (\d+) participants, .*?updates: (\d+), ([\d.]+) ms on average, ([\d.]+) ms at most\. "
                          r"The recorder's part: ([\d.]+) ms on average, ([\d.]+) ms at most, (\d+) times over 1 ms;.* (\d+) KB of memory at most", line)
        if found:
            state, area, instance, people, ticks, average, most, own, own_most, long, memory = found.groups()
            costs[instance] = area, state, float(average), float(own)
            said.append(f"cost, map {area} instance {instance}, key {state}: {people} fighters, {ticks} updates of {average} ms on average ({most} at most), "
                        f"of that the recorder {own} ms ({own_most} at most, {long} times over 1 ms), {memory} KB of memory")
    for area in sorted({area for area, state, _, _ in costs.values() if state == "on"}):
        own = max(own for where, state, _, own in costs.values() if where == area and state == "on")
        check(own < MOST_MS, f"map {area}: recording costs less than {MOST_MS:.0f} ms a tick on average ({own:.3f})")
    if "keyoff" in matches and "watch" in matches:
        instances = {match: instance for match, (_, instance, _, _) in zip(matches, gone)}
        off, on = costs.get(instances.get("keyoff")), costs.get(instances.get("watch"))
        same = bool(off and on) and off[:2] == (on[0], "off") and on[1] == "on"
        check(same, "the same kind of match was measured with the key off and on")
        if same:
            said.append(f"cost, map {on[0]}: an update takes {off[2]:.3f} ms with the key off and {on[2]:.3f} ms with it on")
    said += [line for line in lines if "a clip of" in line or " points, " in line]
    return said, bad


if __name__ == "__main__":
    said, bad = verdict(Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace"), sys.argv[2:])
    print("\n".join(said))
    sys.exit(1 if bad else 0)
