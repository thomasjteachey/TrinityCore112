"""python blood_spray_report.py <qa run folder of blood_spray.lua or blood_spray_cost.lua>

The run's checks and, for the second, what the two settings cost. The windows come in blocks of off, on, on, off, so a load
that rises or falls during a block cancels out. The control is the same sum for states that are alike (last against first): it
has to come out around 0, and its spread is the noise. Exit code 0: every check passed and the run came to its end."""
import re
import statistics as st
import sys
from pathlib import Path

log = (Path(sys.argv[1]) / 'MadosSelfTestLog.lua').read_text(encoding='utf-8', errors='replace')
log = log[max(log.rfind('in world, '), 0):]        # the log keeps the runs before
lines = [re.sub(r'^\s*"|",\s*(--.*)?$', '', line) for line in log.splitlines() if ' SPRAY ' in line or 'LUA ERROR' in line]
for line in lines:
    if not re.search(r'SPRAY (shot|burst|COST) ', line) and not re.search(r'CHECK ok a blow of', line):
        print(line)


def told(name, values):
    mean, error = st.mean(values), st.stdev(values) / len(values) ** 0.5
    print(f'  {name}: {mean:+.3f} ms a frame, 95 % between {mean - 2.2 * error:+.3f} and {mean + 2.2 * error:+.3f}, middle {st.median(values):+.3f}')


cost = [(what, int(on), float(ms), float(most), int(n)) for what, on, ms, most, n in re.findall(r'COST (\S+) (\d+) ([\d.]+) ([\d.]+) (\d+)', '\n'.join(lines))]
for what in ('first-none', 'first-spray', 'first-both'):
    rows = [r for r in cost if r[0] == what]
    if rows:
        print(f'{what}: longest frame of each second, ms: ' + ' '.join(f'{r[3]:.1f}' for r in rows) + f'; {st.mean(r[2] for r in rows):.2f} ms a frame')
for what in ('spray', 'wear'):
    rows = [r for r in cost if r[0] == what]
    if not rows:
        continue
    blocks = [rows[i:i + 4] for i in range(0, len(rows) - 3, 4)]
    assert all([r[1] for r in b] == [0, 1, 1, 0] for b in blocks), 'blocks out of step'
    print(f'{what}: {len(blocks)} blocks')
    for on in (0, 1):
        some = [r for r in rows if r[1] == on]
        ms = st.mean(r[2] for r in some)
        print(f'  {"on " if on else "off"} {ms:.3f} ms a frame = {1000 / ms:.1f} FPS; longest frame {max(r[3] for r in some):.1f} ms, in the middle window {st.median(r[3] for r in some):.1f}')
    told('on minus off', [(b[1][2] + b[2][2] - b[0][2] - b[3][2]) / 2 for b in blocks])
    told('control     ', [(b[3][2] - b[0][2] + b[2][2] - b[1][2]) / 2 for b in blocks])
bad = sum('CHECK FAIL' in line for line in lines)
over = any(line.endswith('SPRAY done') for line in lines)
print(f"== {sum('CHECK ok' in line for line in lines)} ok, {bad} bad{'' if over else ', and it did not come to its end'}")
sys.exit(int(bad > 0 or not over))
