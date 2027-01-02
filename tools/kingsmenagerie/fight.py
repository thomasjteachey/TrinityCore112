#!/usr/bin/env python3
"""Three scripted players in the King's Menagerie on a private realm, each hitting a training dummy for as long as a stampede comes back.

  fight.py <world port> <seconds> <case>...      a case: <account>:<session key in hex>:<guid>:<name>:<map,x,y,z>, in the order of CASES

fight.sh makes the accounts, dresses the characters and gives them their pets. Speaks the protocol with petgarden/visit.py's Player."""
import math, os, re, struct, sys, threading, time
from pathlib import Path

source = (Path(__file__).resolve().parent / 'visit.py').read_text(encoding='utf8')
exec(source[:source.index("\nREALM = int(")])
REALM, PLAYERS = int(os.environ.get('REALM', '9')), []
NIBBLE, TRAMPLE, STAT0 = 94725, 94726, 6 + 0x4E
DUMMY = int(os.environ.get('TARGET', '31146'))    # a dummy of level 83; armor takes two thirds of every bite there
# language, pieces, one bite, its pause, one trample, what they lend; how many pets follows from how many the realm says they own
CASES = {'hers': (1, 8, 9, 4.0, 10, None), 'perfect': (7, 8, 9, 3.2, 10, (40, 20, 20, 100)), 'two': (7, 2, 9, 3.2, 0, None)}


class Fighter(Player):
    def handle(self, op, d):
        self.__dict__.setdefault('hits', []); self.__dict__.setdefault('fields', {})
        if op == 0x250:
            target, at = packed(d, 0); who, at = packed(d, at); spell, damage = struct.unpack_from('<II', d, at); tail = d[at + 8:]
            if who == self.guid: self.hits.append((time.time(), spell, damage, struct.unpack_from('<I', d, at + 13)[0], target))
        super().handle(op, d)

    def objects(self, d):
        super().objects(d)
        mine = b'\x00' + pack(self.guid); at = d.find(mine)
        while at >= 0:    # our own fields as they change
            p = at + len(mine); blocks = d[p]; p += 1
            if 0 < blocks <= 42 and p + 4 * blocks <= len(d):
                mask = int.from_bytes(d[p:p + 4 * blocks], 'little'); p += 4 * blocks
                if p + 4 * bin(mask).count('1') <= len(d):
                    for bit in range(32 * blocks):
                        if mask >> bit & 1: self.fields[bit] = struct.unpack_from('<I', d, p)[0]; p += 4
            at = d.find(mine, at + 1)


def run(port, seconds, label, account, key, guid, name, place, results):
    try: results[label] = fight(port, seconds, label, account, key, int(guid), name, place)
    except BaseException as e: check(False, '%s: %r' % (label, e))


def fight(port, seconds, label, account, key, guid, name, place):
    language, pieces, bite, pause, trample, lent = CASES[label]; p = Fighter(label, port, account, key, guid); x, y, z = map(float, place.split(',')[1:])
    say = lambda text: p.send(0x95, struct.pack('<II', 1, language) + text.encode() + b'\0')
    came = time.time()
    while time.time() - came < 12 and not any("King's Menagerie" in t for t in p.said): p.pump(0.25)
    log(label, 'told after %.1f s' % (time.time() - came)); p.pump(1); told = [t for t in p.said if "King's Menagerie" in t]; log(label, told)
    if not check(len(told) == 1 and re.search(r'you own (\d+) companion', told[0]), '%s: told once what they have' % label): n = len(p.said); say('.gps'); p.pump(1); log(label, p.said[n:]); return None
    owned = int(re.search(r'you own (\d+)', told[0]).group(1)); fighters = min(10, int(math.sqrt(owned))) if pieces >= 6 else 1; herd = min(25, owned) if pieces >= 8 else 0
    check(('%d fight at your side' % fighters if fighters > 1 else 'fights at your side') in told[0], '%s: %d of %d fight' % (label, fighters, owned))
    if pieces >= 4 and lent is not None: check('%d Stamina, %d Intellect, %d Spirit and %d spell power' % lent in told[0], '%s: what the pets lend' % label)
    stats = [p.fields.get(STAT0 + i) for i in (2, 3, 4)]; log(label, 'Stamina, Intellect, Spirit as last sent: %s' % stats)
    quiet, static = len(p.hits), set(p.units); p.units.clear(); say('.cheat god on'); p.pump(0.3); say('.npc add temp %d' % DUMMY); p.pump(1.5)
    dummies = [g for g in p.units if g >> 24 & 0xFFFFFF == DUMMY]
    if not check(dummies, '%s: a dummy' % label): log(label, p.said[-6:]); return None

    def attack(target):
        spot = p.units[target]; p.walk(spot[0] + 1.5, spot[1], spot[2])
        p.send(0xDA, pack(guid) + struct.pack('<IHI4fI', 0, 0, int(time.time() * 1000) & 0xffffffff, spot[0] + 1.5, spot[1], spot[2], math.pi, 0))
        p.send(0x13D, struct.pack('<Q', target)); p.send(0x141, struct.pack('<Q', target))
    dummy = dummies[-1]; attack(dummy); began = time.time(); pets = set()
    while time.time() - began < seconds: p.pump(0.5); pets |= {g for g in p.units if g >> 48 == 0xF130 and g >> 24 & 0xFFFFFF != DUMMY and g not in static}
    hits = [h for h in p.hits[quiet:] if h[1] in (NIBBLE, TRAMPLE)]; raw = lambda h: h[2]
    nibbles, tramples = [h for h in hits if h[1] == NIBBLE], [h for h in hits if h[1] == TRAMPLE]
    check(all(h[4] == dummy for h in hits), '%s: nobody else was bitten' % label)
    steady = [h for h in nibbles if h[0] - began > 12]; span = seconds - 12; rate = len(steady) / span; want = fighters / pause
    log(label, '%d bites of %s, %.2f a second (%d pets would do %.2f); tramples %s' % (len(nibbles), sorted({raw(h) for h in nibbles}), rate, fighters, want, sorted({raw(h) for h in tramples})))
    check(abs(len(steady) - want * span) <= max(1, want * span * 0.15), '%s: as many bites as %d pets do' % (label, fighters)); check(nibbles and max(raw(h) for h in nibbles) <= bite, '%s: no bite over %d' % (label, bite))
    bursts = [h for i, h in enumerate(tramples) if not i or h[0] - tramples[i - 1][0] > 20]; log(label, 'stampedes at %s s, %d tramples' % ([round(h[0] - began) for h in bursts], len(tramples)))
    check(len(bursts) == ((2 if seconds > 72 else 1) if herd else 0) and len(tramples) <= herd * max(1, len(bursts)) and len(tramples) >= herd * len(bursts) * 0.6, '%s: the stampedes, %d pets each' % (label, herd))
    total = sum(raw(h) for h in hits) / seconds; log(label, 'the pets did %.1f damage a second' % total); check(total <= 32.5, '%s: under the ceiling' % label)
    log(label, 'kinds of pets seen: %d' % len({g >> 24 & 0xFFFFFF for g in pets}))
    # asleep: nobody wakes it
    p.send(0x142); p.pump(0.5); say('.aura 118'); p.pump(1.5); n = len(p.hits); p.pump(5); woke = [h for h in p.hits[n:] if h[1] in (NIBBLE, TRAMPLE) and h[4] == dummy]; log(label, 'bitten while it slept: %s' % sorted({h[4] >> 24 & 0xFFFFFF for h in p.hits[n:]})); check(len(woke) == 0, '%s: a sheep is left alone (%d bites)' % (label, len(woke)))
    say('.unaura 118'); say('.npc delete'); p.pump(1); n = len(p.hits); p.pump(10); check(not [h for h in p.hits[n:] if h[1] in (NIBBLE, TRAMPLE)], '%s: after the fight nobody is bitten' % label)
    left = [g for g in p.units if g in pets and g >> 24 & 0xFFFFFF != 854]    # a jungle stalker passes by there; check(not left, '%s: the pets have gone home (still here: %s)' % (label, [g >> 24 & 0xFFFFFF for g in left]))
    if label == 'two':    # gone in the middle of a fight; fight.sh sees whether the realm survives it
        say('.npc add temp %d' % DUMMY); p.pump(1); new = [g for g in p.units if g >> 24 & 0xFFFFFF == DUMMY and g != dummy]
        if check(new, 'two: another one'): attack(new[-1]); n = len(p.hits); p.pump(9); check(len(p.hits) > n, 'two: bitten again'); p.sock.close()
    return total


if __name__ == '__main__':
    port, seconds, cases = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3:]; results = {}; threads = []
    only = os.environ.get('ONLY', ','.join(CASES)).split(',')    # alone, where a mob that fights back would turn on the others
    for label, case in [c for c in zip(CASES, cases) if c[0] in only]: threads.append(threading.Thread(target=run, args=(port, seconds, label, *case.split(':'), results))); threads[-1].start(); time.sleep(0.5)
    for t in threads: t.join()
    log('ALL', '%s' % {k: v and round(v, 1) for k, v in results.items()}); print('FAILED: %d' % len(FAILED)); [print('  ', f) for f in FAILED]; sys.exit(bool(FAILED))
