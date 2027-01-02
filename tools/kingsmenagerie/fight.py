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
DUMMY = 31146
# what they wear and have: pieces, companions, every skill -> fighters, one bite, its pause, one trample, the herd, what each stat gains
CASES = {'hers': (8, 22, 0, 4, 5, 4.0, 6, 22, 0), 'perfect': (8, 232, 100, 10, 9, 3.2, 10, 25, 20), 'two': (2, 232, 100, 1, 9, 3.2, 0, 0, 0)}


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
    pieces, owned, skill, fighters, bite, pause, trample, herd, lent = CASES[label]; p = Fighter(label, port, account, key, guid); x, y, z = map(float, place.split(',')[1:])
    say = lambda text: p.send(0x95, struct.pack('<II', 1, 0) + text.encode() + b'\0')
    p.pump(6); told = [t for t in p.said if "King's Menagerie" in t]; log(label, told)
    check(len(told) == 1 and 'you own %d companion' % owned in told[0], '%s: told once what they have' % label)
    if pieces >= 4: check('%d Stamina, %d Intellect and %d Spirit' % (lent, lent, lent) in told[0], '%s: what the pets lend' % label)
    stats = [p.fields.get(STAT0 + i) for i in (2, 3, 4)]; log(label, 'Stamina, Intellect, Spirit as last sent: %s' % stats)
    quiet = len(p.hits); p.units.clear(); say('.cheat god on'); p.pump(0.3); say('.npc add temp %d' % DUMMY); p.pump(1.5)
    dummies = [g for g in p.units if g >> 24 & 0xFFFFFF == DUMMY]
    if not check(dummies, '%s: a dummy' % label): return None
    dummy = dummies[-1]; spot = p.units[dummy]; p.walk(spot[0] + 1.5, spot[1], spot[2])
    p.send(0xDA, pack(guid) + struct.pack('<IHI4fI', 0, 0, int(time.time() * 1000) & 0xffffffff, spot[0] + 1.5, spot[1], spot[2], math.pi, 0))
    p.send(0x13D, struct.pack('<Q', dummy)); p.send(0x141, struct.pack('<Q', dummy)); began = time.time(); pets = set()
    while time.time() - began < seconds: p.pump(0.5); pets |= {g for g in p.units if g >> 48 == 0xF130 and g >> 24 & 0xFFFFFF != DUMMY}
    hits = [h for h in p.hits[quiet:] if h[1] in (NIBBLE, TRAMPLE)]; raw = lambda h: h[2]
    nibbles, tramples = [h for h in hits if h[1] == NIBBLE], [h for h in hits if h[1] == TRAMPLE]
    check(all(h[4] == dummy for h in hits), '%s: nobody else was bitten' % label)
    steady = [h for h in nibbles if h[0] - began > 12]; span = seconds - 12; rate = len(steady) / span; want = fighters / pause
    log(label, '%d bites of %s, %.2f a second (%d pets would do %.2f); tramples %s' % (len(nibbles), sorted({raw(h) for h in nibbles}), rate, fighters, want, sorted({raw(h) for h in tramples})))
    check(want * 0.85 <= rate <= want * 1.03, '%s: as many bites as %d pets do' % (label, fighters)); check(nibbles and max(raw(h) for h in nibbles) <= bite, '%s: no bite over %d' % (label, bite))
    bursts = [h for i, h in enumerate(tramples) if not i or h[0] - tramples[i - 1][0] > 20]; log(label, 'stampedes at %s s, %d tramples' % ([round(h[0] - began) for h in bursts], len(tramples)))
    check(len(bursts) == ((2 if seconds > 72 else 1) if herd else 0) and len(tramples) <= herd * max(1, len(bursts)) and len(tramples) >= herd * len(bursts) * 0.8, '%s: the stampedes, %d pets each' % (label, herd))
    total = sum(raw(h) for h in hits) / seconds; log(label, 'the pets did %.1f damage a second' % total); check(total <= 32.5, '%s: under the ceiling' % label)
    # asleep: nobody wakes it
    say('.aura 118'); p.pump(1.5); n = len(p.hits); p.send(0x142); p.pump(5); woke = [h for h in p.hits[n:] if h[1] in (NIBBLE, TRAMPLE)]; check(len(woke) == 0, '%s: a sheep is left alone (%d bites)' % (label, len(woke)))
    say('.unaura 118'); say('.npc delete'); p.pump(1); n = len(p.hits); p.pump(8); check(not [h for h in p.hits[n:] if h[1] in (NIBBLE, TRAMPLE)], '%s: after the fight nobody is bitten' % label)
    left = [g for g in p.units if g >> 48 == 0xF130 and g in pets]; check(not left, '%s: the pets have gone home (%d still here)' % (label, len(left)))
    return total


if __name__ == '__main__':
    port, seconds, cases = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3:]; results = {}; threads = []
    for label, case in zip(CASES, cases): threads.append(threading.Thread(target=run, args=(port, seconds, label, *case.split(':'), results))); threads[-1].start(); time.sleep(0.5)
    for t in threads: t.join()
    log('ALL', '%s' % {k: v and round(v, 1) for k, v in results.items()}); print('FAILED: %d' % len(FAILED)); [print('  ', f) for f in FAILED]; sys.exit(bool(FAILED))
