#!/usr/bin/env python3
"""Two scripted players and one /fart on a private test realm, without a game client. Runs on the game box beside the realm; test.sh starts it.

  test.py <world port> <guid of the one> <guid of the other> <visit.py of tools/petgarden>     reads two lines "account session-key-in-hex" """
import struct, sys, time

port, one, two = (int(a) for a in sys.argv[1:4])
source = open(sys.argv[4]).read(); exec(compile(source[:source.rindex('\nmain();')], sys.argv[4], 'exec'))    # its Player, check and log

DUSTED, FART = 94480, 39
X, Y, Z = -13221.0, 224.0, 33.3


class Guest(Player):
    def __init__(self, *a): self.auras, self.dusted, self.fights, self.casts = {}, [], 0, set(); super().__init__(*a)

    def handle(self, op, d):
        if op in (0x495, 0x496):        # aura updates: slot, spell, flags, level, stacks, [caster], [duration, left]
            to, at = packed(d, 0)
            while at + 5 <= len(d):
                slot, spell = struct.unpack_from('<BI', d, at); at += 5
                if not spell: self.auras.pop((to, slot), None); continue
                flags, level, stacks = d[at:at + 3]; at += 3
                if not flags & 8: _, at = packed(d, at)
                time_ = None
                if flags & 0x20: time_ = struct.unpack_from('<I', d, at)[0]; at += 8
                self.auras[to, slot] = spell
                if spell == DUSTED: self.dusted.append((time.time(), to, flags, stacks, time_)); log(self.label, 'Crop Dusted on %s: flags %#x, %s ms' % (hex(to), flags, time_))
        elif op == 0x143: self.fights += 1
        elif op == 0x132: _, at = packed(d, 0); _, at = packed(d, at); self.casts.add(struct.unpack_from('<I', d, at + 1)[0])
        super().handle(op, d)

    def has(self, who): return any(s == DUSTED and to == who for (to, _), s in self.auras.items())

    def step(self, x, y, z, flags=0):
        self.send(0x26A, struct.pack('<Q', self.guid)); self.send(0xEE, pack(self.guid) + struct.pack('<IHI4fI', flags, 0, int(time.time() * 1000) & 0xffffffff, x, y, z, 0, 0)); self.pos = [x, y, z, 0]

    def fart(self): self.send(0x104, struct.pack('<IIQ', FART, 0, 0))

    def say(self, text): self.send(0x95, struct.pack('<II', 1, 7) + text.encode() + b'\0')


def both(seconds):
    end = time.time() + seconds
    while time.time() < end:
        for p in PLAYERS: p.pump(0.02)


def clean(a, b):
    """nobody has it, both far from any cloud"""
    a.step(X, Y, Z); b.step(X + 25, Y, Z); both(0.3)
    for p in (a, b): p.say('.unaura %d' % DUSTED)
    both(0.7); a.dusted, b.dusted = [], []
    check(not b.has(b.guid) and not a.has(a.guid), 'nobody has it to begin with')


def main():
    keys = [l.split() for l in sys.stdin if l.strip()]
    a = Guest('one', port, *keys[0], one); PLAYERS.append(a); b = Guest('two', port, *keys[1], two); PLAYERS.append(b)
    both(1.5); clean(a, b)
    # the one faces east (0), so the cloud hangs 0.6 yd to the west of them. The other runs past in heartbeat steps of 3.5 yd, over the middle of it
    a.fart(); both(0.6); b.step(X - 0.6, Y, Z); both(0.1); b.step(X + 25, Y, Z); both(0.9)
    check(not b.dusted, 'nothing before the cloud is there')
    for k in range(8): b.step(X - 0.6 - 12.2 + 3.5 * k, Y + 1.2, Z, 1); both(0.25)
    b.step(X + 25, Y, Z); both(0.4); mine = [d for d in b.dusted if d[1] == b.guid]
    check(len(mine) == 1, 'whoever runs through it gets it, once: %d' % len(mine))
    if mine: check(mine[0][2] & 0x80 and mine[0][4] and 295000 < mine[0][4] <= 300000, 'a debuff, for 5 minutes: flags %#x, %s ms' % (mine[0][2], mine[0][4]))
    check(not a.has(a.guid), 'the one who did it does not'); check(not a.fights and not b.fights, 'it is no attack')
    # one of a long way: two looks, the cloud between them
    clean(a, b); a.fart(); both(1.4); b.step(X - 0.6, Y - 5, Z, 1); both(0.5); b.step(X - 0.6, Y + 5, Z, 1); both(0.5)
    check(len([d for d in b.dusted if d[1] == b.guid]) == 1, 'also when it lies between two of their steps')
    # past it at 6 yd, over it at 8 yd up, and too late
    clean(a, b); a.fart(); both(1.4)
    for k in range(6): b.step(X - 8 + 3 * k, Y + 6, Z, 1); both(0.2)
    b.step(X - 0.6, Y, Z + 8, 1); both(0.4); check(not b.dusted, 'not 6 yd beside it nor 8 yd over it')
    b.step(X + 25, Y, Z); both(4.5); b.step(X - 0.6, Y, Z); both(0.8); check(not b.dusted, 'not once it is gone')
    # the one walks off: the cloud stays
    clean(a, b); a.fart(); both(1.4); a.step(X + 15, Y, Z); both(0.4); b.step(X + 15, Y + 1, Z); both(0.5); check(not b.dusted, 'it does not follow the one who did it')
    b.step(X - 0.6, Y, Z); both(0.6); check(b.has(b.guid), 'it stays where it was let out')
    b.say('.save'); both(1.5); amount = subprocess.run(['mysql', '--defaults-file=' + os.path.expanduser('~/itemforge/my.cnf'), '-NB', 'rtstest_characters', '-e',
        'SELECT amount0, maxDuration FROM character_aura WHERE guid=%d AND spell=%d' % (b.guid, DUSTED)], capture_output=True, text=True).stdout.split()
    check(amount == ['-1', '300000'], 'one Spirit less, and a logout does not lose it: %s' % amount)
    # Divine Shield, Cleanse Spirit, Cleanse, on oneself
    self_cast = lambda spell: (b.send(0x13D, struct.pack('<Q', b.guid)), b.say('.cast self %d triggered' % spell), both(0.8))
    self_cast(642); check(any(s == 642 and to == b.guid for (to, _), s in b.auras.items()), 'Divine Shield is up'); check(b.has(b.guid), 'an immunity does not take it off')
    self_cast(51886); self_cast(4987); check({51886, 4987} <= b.casts, 'both dispels were cast: %s' % sorted(b.casts)); check(b.has(b.guid), 'nor do Cleanse Spirit and Cleanse')
    b.say('.unaura 642'); b.say('.unaura %d' % DUSTED); both(0.5); check(not b.has(b.guid), 'clean again')


main(); print('FART %s' % ('FAIL: %d' % len(FAILED) if FAILED else 'ok'))
