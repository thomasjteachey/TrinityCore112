"""python battle_wear_cost.py <qa run folder of battle_wear_cost.lua>

What battle wear costs, from the run's "COST <on> <ms a frame> <characters worn>" lines. They come in blocks of off, on, on,
off, so a load that rises or falls during a block cancels out. The control is the same sum for states that are alike
(last against first): it has to come out around 0, and its spread is the noise."""
import re
import statistics as st
import sys
from pathlib import Path

log = (Path(sys.argv[1]) / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
log = log[log.rfind('in world, '):]        # the log keeps the runs before
rows = [(int(a), float(b), int(c)) for a, b, c in re.findall(r'COST (\d) ([\d.]+) (\d+)', log)]
blocks = [rows[i:i + 4] for i in range(0, len(rows) - 3, 4)]
assert all([r[0] for r in b] == [0, 1, 1, 0] for b in blocks), 'blocks out of step'


def told(name, values):
    mean, error = st.mean(values), st.stdev(values) / len(values) ** 0.5
    print(f'{name}: {mean:+.3f} ms a frame, 95 % between {mean - 2.04 * error:+.3f} and {mean + 2.04 * error:+.3f}, middle {st.median(values):+.3f}')


off = [r[1] for r in rows if not r[0]]
on = [r[1] for r in rows if r[0]]
print(f'{len(blocks)} blocks, characters worn {min(r[2] for r in rows if r[0])} to {max(r[2] for r in rows if r[0])}')
print(f'off {st.mean(off):.3f} ms (middle {st.median(off):.3f}), on {st.mean(on):.3f} ms (middle {st.median(on):.3f})')
told('on minus off', [(b[1][1] + b[2][1] - b[0][1] - b[3][1]) / 2 for b in blocks])
told('control     ', [(b[3][1] - b[0][1] + b[2][1] - b[1][1]) / 2 for b in blocks])
