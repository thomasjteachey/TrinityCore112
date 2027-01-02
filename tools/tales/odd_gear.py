#!/usr/bin/env python3
# Dresses ordinary world bots in the odd gear and counts what it does to them while they go about their day.
#   odd_gear.py [minutes]       needs Logger.scripts.oddgear = 2,Console Server on the test realm; ends early once everything was seen
import sys, re, time, random, subprocess, runpy, os
D = os.path.dirname(os.path.abspath(__file__))
src = open(D + '/adventures_drive.py').read()
env = {'__file__': D + '/adventures_drive.py'}
exec(src[:src.index('# --- what can be said')], env)        # cmd(), LOG, RS
cmd, LOG, RS = env['cmd'], env['LOG'], env['RS']
GEAR = {        # item: what it logs
    43483: ['is only mud'], 24535: ['kneels'], 26602: ['goes in circles', 'rows'], 25798: ['goes in circles'], 25801: ['comes apart', 'is back together'],
    29455: ['is flat', 'bite of the cheese'], 18438: ['is flat', 'bite of the cheese'], 33799: ['does not look round'], 24566: [], 38693: ['the sword goes first', 'Hello! Is it you now'],
    13472: ['takes the look'], 38738: ['a bird lands'], 35485: ['the launcher fires'], 21759: ['a chicken in it'], 33162: ['has a drink', 'sways'],
    32191: ['last words'], 3896: ['taken away by the boots'], 21036: ['somebody dances']}
rows = subprocess.run([RS, 'sql', 'characters'], input="SELECT name FROM characters WHERE online=1 AND level BETWEEN 20 AND 60 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657) ORDER BY RAND();",
                      capture_output=True, text=True).stdout.split()[1:]
f = open(LOG, errors='replace')
f.seek(0, 2)
wears, count, refused = {}, {k: 0 for k in GEAR}, {}
MOST = 9
for n in rows:
    for k in sorted(GEAR, key=lambda k: count[k]):
        if count[k] >= MOST:
            continue
        r = cmd('.tales wear %s %d' % (n, k))
        if ' wears ' in r:
            wears.setdefault(n, []).append(k)
            count[k] += 1
        elif 'cannot' in r:
            refused[k] = refused.get(k, 0) + 1
        if 'No such' in r or len(wears.get(n, [])) >= 4:
            break
    if min(count.values()) >= MOST:
        break
print('worn by', {k: count[k] for k in GEAR}, 'refused', refused, flush=True)
seen, end, odd = {}, time.time() + 60 * float(sys.argv[1] if len(sys.argv) > 1 else 5), set()
# Some of it only works on somebody who is badly off: see to that. And of the gauntlet there is a smaller wearer to be seen.
LOW, size, turn, next_low = {25801: 1, 33162: 50, 24566: 20, 3896: 30}, {}, 0, 0.0
while time.time() < end:
    if time.time() > next_low:
        next_low, turn = time.time() + 2, turn + 1
        for n, worn in wears.items():
            for k in LOW:
                if k in worn and (k != 25801 or (25801, 'comes apart') not in seen) and turn % 3 == hash(n) % 3:
                    cmd('.tales wear %s health %d' % (n, LOW[k]))
        for n, worn in wears.items():
            if 24566 in worn and turn % 3 == 0:
                if m := re.search(r'size ([\d.]+)', cmd('.tales look ' + n)):
                    size.setdefault(n, set()).add(float(m[1]))
    for l in f.readlines():
        for k, says in GEAR.items():
            for s in says:
                if s in l:
                    seen[(k, s)] = seen.get((k, s), 0) + 1
        if 'could not be' in l:
            odd.add(l.strip())
    if any(len(v) > 1 for v in size.values()) and all((k, s) in seen or (s == 'rows') for k, ss in GEAR.items() for s in ss):
        break
    time.sleep(0.5)
for k, ss in GEAR.items():
    print(k, {s: seen.get((k, s), 0) for s in ss})
print('sizes with the gauntlet', {n: sorted(v) for n, v in size.items()})
print('odd', odd)
