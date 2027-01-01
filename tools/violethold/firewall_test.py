#!/usr/bin/env python3
"""A scripted mage in a Violet Hold run on a private test realm, without a game client: learns Firewall at the broker, raises it in front of
an enemy that runs through it, and counts hits, slows and flames. Runs on the game box beside the realm; firewall_test.sh starts it.

  firewall_test.py <world port> <guid of the mage> <visit.py of tools/petgarden>     reads "account session-key-in-hex" from stdin"""
import math, os, re, struct, sys, time

port, guid = int(sys.argv[1]), int(sys.argv[2])
source = open(sys.argv[3]).read(); exec(compile(source[:source.rindex('\nmain();')], sys.argv[3], 'exec'))    # its Player, check and log

WALL, HIT, FLAME, COMBUSTION, BROKER, ENEMY = 94478, 94479, 46836, 11129, 900117, 15773    # an enemy without spells
CENTRE = 1886.3, 803.1, 38.5


class Mage(Player):
    def __init__(self, *a):
        self.hits, self.slows, self.flames, self.gone, self.refused, self.learned, self.forgot, self.casts, self.misses = [], [], {}, {}, [], [], [], 0, []
        super().__init__(*a)

    def handle(self, op, d):
        now = time.time()
        if op == 0x250:
            to, at = packed(d, 0); by, at = packed(d, at); spell, damage = struct.unpack_from('<II', d, at)
            if spell == HIT: self.hits.append((now, to, damage))
        elif op == 0x24B and struct.unpack_from('<I', d)[0] == HIT: self.misses.append(now)
        elif op in (0x495, 0x496):
            to, at = packed(d, 0)
            while at + 5 <= len(d):
                spell = struct.unpack_from('<I', d, at + 1)[0]
                if spell == HIT: self.slows.append((now, to))
                if op == 0x496: break
                break
        elif op == 0x130 and struct.unpack_from('<I', d, 1)[0] == WALL: self.refused.append(d[5])
        elif op == 0x132:
            _, at = packed(d, 0); _, at = packed(d, at)
            if struct.unpack_from('<I', d, at + 1)[0] == WALL: self.casts += 1
        elif op == 0x12B: self.learned.append(struct.unpack_from('<I', d)[0])
        elif op == 0x203: self.forgot.append(struct.unpack_from('<I', d)[0])
        elif op in (0xAA, 0x215):
            g = struct.unpack_from('<Q', d)[0]
            if g in self.flames: self.gone.setdefault(g, now)
        super().handle(op, d)

    def objects(self, d):
        super().objects(d)
        for m in re.finditer(rb'[\x02\x03]', d):      # create block, packed guid, type 6 (dynamic object), flags, no transport, position
            try:
                g, at = packed(d, m.start() + 1)
                if g >> 48 != 0xF100 or d[at] != 6 or not struct.unpack_from('<H', d, at + 1)[0] & 0x100 or d[at + 3]: continue
                if struct.pack('<I', FLAME) in d[at:at + 120]: self.flames.setdefault(g, (time.time(), struct.unpack_from('<3f', d, at + 4)))
            except (IndexError, struct.error): pass

    def say(self, text): self.send(0x95, struct.pack('<II', 1, 7) + text.encode() + b'\0'); self.pump(0.5)

    def floor(self, x, y, z):
        """the ground there, as .gps tells it"""
        self.walk(x, y, z); since = len(self.said); self.say('.gps'); text = ' '.join(self.said[since:])
        m = re.search(r'FloorZ: (-?[0-9.]+)', text); check(m, 'the ground at %.0f %.0f: %s' % (x, y, m[1] if m else text)); return float(m[1]) if m else z

    def wall(self, x, y, z):
        """raises it and returns what came of it in eight seconds"""
        self.say('.cooldown'); self.hits, self.slows, self.flames, self.gone, self.misses, self.casts, self.refused = [], [], {}, {}, [], 0, []
        self.send(0x12E, struct.pack('<BIBI', 1, WALL, 0, 0x40) + b'\0' + struct.pack('<3f', x, y, z)); self.pump(8)
        log(self.label, 'casts %d refused %s hits %s misses %d slows %d flames %d' % (self.casts, self.refused, [(hex(t), n) for _, t, n in self.hits], len(self.misses), len(self.slows), len(self.flames)))
        who = [t for _, t, _ in self.hits]; check(len(who) == len(set(who)), 'nobody is hit twice by one cast, the enemies of the waves neither')


def main():
    name = os.environ['MAGE_NAME']; mage = Mage('mage', port, *sys.stdin.read().split(), guid); PLAYERS.append(mage); mage.pump(2)
    mage.say('.learn %d' % WALL); mage.wall(*mage.pos[:3])
    check(mage.casts == 0 and mage.refused, 'outside the Violet Hold it is refused: %s' % mage.refused); mage.say('.unlearn %d' % WALL); mage.learned, mage.forgot = [], []
    mage.say('.vhr run ' + name); mage.wait(lambda: mage.map == 608 or mage.map not in (0, 1, None), 20, 'in the run'); mage.pump(2); mage.say('.cheat god on')
    # the broker of the game master: Firewall is on offer, Combustion is not
    mage.walk(*CENTRE); mage.pump(1); mage.units = {}; mage.say('.vhr broker'); mage.pump(1); offers, page = [], mage.talk(BROKER) or []
    while True:
        offers += page
        if any('Learn Firewall' in t for t in page): mage.pick('Learn Firewall'); break
        if not any(t.startswith('Next page') for t in page): break
        mage.pick('Next page'); page = [t for _, t in mage.menu[1]] if mage.menu else []
    check(any('Learn Firewall (Mage)' in t for t in offers), 'the broker offers it'); check(not any('Combustion' in t for t in offers), 'no Combustion among %d offers' % len(offers))
    mage.pump(1); check(WALL in mage.learned, 'learned it')
    # the gates open after 30 s; nothing may be fought before
    mage.pump(max(0, 36 - (time.time() - T0)))
    x, y, z = CENTRE; floors = [mage.floor(x + d, y, z) for d in (8, 14, 21)]; mage.walk(x + 16, y, z); mage.pump(0.3); mage.units = {}; mage.say('.npc add temp %d' % ENEMY); mage.walk(x, y, z); mage.wall(x + 8, y, floors[0])
    enemy = next((g for g in mage.units if g >> 24 & 0xFFFFFF == ENEMY), 0); check(enemy, 'the enemy stands there')
    mine = lambda: [h for h in mage.hits if h[1] == enemy]; count = lambda: len(mine()) + len(mage.misses)
    check(mage.casts == 1, 'the wall is cast'); check(len(mage.flames) == 5, 'five flames: %d' % len(mage.flames))
    spots = sorted(p for _, p in mage.flames.values()); wide = max((math.dist(a[:2], b[:2]) for a in spots for b in spots), default=0)
    check(7.5 < wide < 8.5 and all(abs(p[0] - x - 8) < 0.5 for p in spots), 'they stand across the way, %.1f yd from first to last' % wide)
    lasted = [mage.gone[g] - mage.flames[g][0] for g in mage.gone]; check(len(lasted) == 5 and all(5 < s < 7.5 for s in lasted), 'they burn 6 s: %s' % [round(s, 1) for s in lasted])
    check(count() == 1, 'whoever runs through is hit once: %d' % count()); check(all(300 < h[2] < 1000 for h in mine()), 'damage %s' % [h[2] for h in mine()])
    if mine(): check(any(s[1] == enemy for s in mage.slows), 'and is slowed')
    # it stands before the mage now: a wall over there passes it by, one where it stands gets it again, once in six seconds
    # and another enemy comes through over there, where the floor is uneven
    mage.walk(x + 21, y, floors[2]); mage.pump(0.3); mage.say('.npc add temp %d' % ENEMY); mage.walk(x, y, z); mage.wall(x + 14, y, floors[1])
    second = [h for h in mage.hits if h[1] != enemy and h[1] >> 24 & 0xFFFFFF == ENEMY]; check(mage.casts == 1 and not mine(), 'a wall 14 yd away leaves it alone: %d' % len(mine()))
    check(len(second) + len(mage.misses) == 1, 'the second enemy is hit there: %d' % len(second))
    check(len(mage.flames) == 5, 'five flames there too: %d at %s' % (len(mage.flames), sorted(tuple(round(v, 1) for v in p) for _, p in mage.flames.values())))
    at = mage.where(enemy); log('mage', 'the enemy is at %s' % (tuple(round(v, 1) for v in at),))
    mage.wall(*at); check(mage.casts == 1 and (len(mine()) == 1 or mage.misses), 'standing in it for 6 s is one hit too: %d' % len(mine()))
    mage.send(0x2E1, bytes(8)); mage.wait(lambda: WALL in mage.forgot, 20, 'forgets it on the way out'); mage.wait(lambda: mage.map in (0, 1), 15, 'outside again')


main(); print('FIREWALL %s' % ('FAIL: %d' % len(FAILED) if FAILED else 'ok'))
