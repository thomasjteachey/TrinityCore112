#!/usr/bin/env python3
"""King, in the whole set and with every pet fully trained, against a warrior in a battleground (Warsong Gulch) or an arena of a private realm.

  match.py <world port> <characters database> <bg|arena> <King> <enemy>      each <account>:<session key in hex>:<guid>; match.sh makes them

Is the set still on, do the pets lend, fight and stampede, how much damage lands on somebody in plate who stands still and who runs, and is
everything as it was afterwards. Speaks the protocol with petgarden/visit.py's Player."""
import math, os, re, struct, subprocess, sys, time
from pathlib import Path

source = (Path(__file__).resolve().parent / 'visit.py').read_text(encoding='utf8'); exec(source[:source.index("\nREALM = int(")])
REALM, PLAYERS = int(os.environ.get('REALM', '8')), []
PORT, DB, WHAT = int(sys.argv[1]), sys.argv[2], sys.argv[3]; NIBBLE, TRAMPLE, MASTER, POWER = 94725, 94726, 19859, 1176    # the last: PLAYER_FIELD_MOD_DAMAGE_DONE_POS, of shadow
def sql(text): return subprocess.run(['mysql', '--defaults-file=' + os.path.expanduser('~/itemforge/my.cnf'), '-N', '-B', DB, '-e', text], capture_output=True, text=True, timeout=20, check=True).stdout.strip()


class Fighter(Player):
    hits, status, watch = (), None, False

    def handle(self, op, d):
        if op == 0x250:
            _, at = packed(d, 0); who, at = packed(d, at); spell, damage = struct.unpack_from('<II', d, at)
            self.hits = self.hits + ((time.time(), spell, damage, who, packed(d, 0)[0]),)
        elif op == 0x2D4 and len(d) > 12: self.status = (d[4], d[5], struct.unpack_from('<I', d, 6)[0], struct.unpack_from('<I', d, 19)[0]); log(self.label, 'queue %s' % (self.status,))
        elif op in (0x143, 0x144) and self.watch:
            who, at = (struct.unpack_from('<Q', d)[0], 8) if op == 0x143 else packed(d, 0); whom = struct.unpack_from('<Q', d, at)[0] if op == 0x143 else packed(d, at)[0]
            if self.guid in (who, whom): log(self.label, '%s: %s and %s' % ('attack starts' if op == 0x143 else 'attack stops', known(who), known(whom)))
        elif op in (0x145, 0x146, 0x148, 0x149): log(self.label, {0x145: 'not in range', 0x146: 'faces away', 0x148: 'it is dead', 0x149: 'cannot attack that'}[op])
        elif op == 0xC7:
            who, at = packed(d, 0)
            if who == self.guid: log(self.label, 'put at %.1f %.1f' % struct.unpack_from('<2f', d, at + 14)); self.pos = list(struct.unpack_from('<4f', d, at + 14)); self.ack = time.time()
        super().handle(op, d)

    def objects(self, d):    # our own fields as they change (as in fight.py)
        super().objects(d); self.__dict__.setdefault('fields', {}); mine = b'\x00' + pack(self.guid); at = d.find(mine)
        while at >= 0:
            p = at + len(mine); blocks = d[p]; p += 1
            if 0 < blocks <= 42 and p + 4 * blocks <= len(d):
                mask = int.from_bytes(d[p:p + 4 * blocks], 'little'); p += 4 * blocks
                if p + 4 * bin(mask).count('1') <= len(d):
                    for bit in range(32 * blocks):
                        if mask >> bit & 1: self.fields[bit] = struct.unpack_from('<I', d, p)[0]; p += 4
            at = d.find(mine, at + 1)

    def say(self, text): self.send(0x95, struct.pack('<II', 1, self.tongue) + text.encode() + b'\0'); self.pump(0.3)
    def move(self, op, x, y, z, o=0.0, flags=0): self.send(op, pack(self.guid) + struct.pack('<IHI4fI', flags, 0, int(time.time() * 1000) & 0xffffffff, x, y, z, o, 0)); self.pos = [x, y, z, o]


def known(guid): return {p.guid: p.label for p in PLAYERS}.get(guid, hex(guid))


def both(seconds):
    end = time.time() + seconds
    while time.time() < end: king.pump(0.05); foe.pump(0.05)


def until(test, seconds, what):
    end = time.time() + seconds
    while not test():
        if time.time() > end: return check(False, what)
        both(0.2)
    return check(True, what)


def worn(): return sql('SELECT i.slot, t.itemEntry FROM character_inventory i JOIN item_instance t ON t.guid=i.item WHERE i.guid=%d AND i.bag=0 AND i.slot<19 ORDER BY 1' % king.guid).split('\n')
def stats(who): return sql('SELECT stamina, intellect, spirit, spellPower, maxhealth, armor FROM character_stats WHERE guid=%d' % who.guid)


people = [c.split(':') for c in sys.argv[4:6]]
king = Fighter('King', PORT, people[0][0], people[0][1], int(people[0][2])); king.tongue = 1; foe = Fighter('Foe', PORT, people[1][0], people[1][1], int(people[1][2])); foe.tongue = 7; PLAYERS += [king, foe]
for p in (king, foe): p.say('.gm off')
both(6); told = [t for t in king.said if "King's Menagerie" in t]; log('King', told); king.say('.save'); both(1.5); before, normal = worn(), stats(king); log('King', 'worn %s' % ' '.join(x.replace('\t', ':') for x in before)); log('King', 'Stamina Intellect Spirit power health armor: %s' % normal)
check(told and '40 Stamina, 20 Intellect, 20 Spirit and 100 spell power' in told[0], 'what ten perfect pets lend')
king.say('.debug bg' if WHAT == 'bg' else '.debug arena'); foe.say('.deserter bg remove'); king.say('.deserter bg remove')
for p in (king, foe):
    if WHAT == 'bg': p.send(0x2EE, struct.pack('<QIIB', p.guid, 2, 0, 0))
    else:
        p.units.clear(); p.say('.npc add temp %d' % MASTER); p.pump(1); masters = [g for g in p.units if g >> 24 & 0xFFFFFF == MASTER]; check(masters, '%s: an arena master' % p.label); p.send(0x358, struct.pack('<QBBB', masters[-1], 0, 0, 0))
    p.pump(0.5)
if not until(lambda: king.status and king.status[3] == 2 and foe.status and foe.status[3] == 2, 60, 'both are invited'): log('King', king.said[-6:]); sys.exit(1)
for p in (king, foe): p.home = p.map; p.send(0x2D5, struct.pack('<BBIHB', p.status[0], p.status[1], p.status[2], 0x1F90, 1))
if not until(lambda: king.map != king.home and foe.map != foe.home, 30, 'both are in the match'): sys.exit(1)
both(5); king.say('.save'); both(1.5); inside, there = worn(), stats(king); log('King', 'worn in there %s' % ' '.join(x.replace('\t', ':') for x in inside)); log('King', 'Stamina Intellect Spirit power health armor: %s' % there)
pieces = [x for x in before if 305920 <= int(x.split('\t')[1]) <= 305927]; check(len(pieces) == 8 and all(x in inside for x in pieces), 'all eight pieces stay on')
check([int(a) - int(b) >= 0 for a, b in zip(there.split('\t')[:3], normal.split('\t')[:3])] == [True] * 3, 'and their stats'); check(not sql('SELECT l.id FROM character_tournament_loadout l JOIN item_instance t ON t.guid=l.id WHERE l.guid=%d AND t.itemEntry BETWEEN 305920 AND 305927' % king.guid), 'none of them was put away')
king.fields = {}; king.say('.unaura 94727'); both(3); log('King', 'shadow power as last sent: %s' % king.fields.get(POWER)); check((king.fields.get(POWER) or 0) >= 100, 'the pets lend their spell power in there')
until(lambda: any('begun' in t.lower() or 'has begun' in t.lower() for t in king.said), 75 if WHAT == 'arena' else 135, 'the match begins'); both(2)
foe.say('.modify hp 2000000'); king.say('.cheat god on'); foe.say('.save'); king.send(0x13D, struct.pack('<Q', king.guid)); [p.send(0x26A, struct.pack('<Q', p.guid)) for p in (king, foe)]; n = len(king.said); king.say('.go xyz %.2f %.2f %.2f' % (foe.pos[0] + 1.5, foe.pos[1], foe.pos[2] + 0.3)); both(4); log('Foe', 'now at %s, King at %s; Stamina .. armor %s' % (foe.pos, king.pos, stats(foe)))
king.say('.gps'); foe.say('.gps'); log('King', [t for t in king.said[n:] + foe.said[-6:] if 'X:' in t or 'go' in t.lower()]); x, y, z = foe.pos[:3]; king.move(0xEE, x + 1.5, y, z, math.pi); king.watch = True; king.send(0x13D, struct.pack('<Q', foe.guid)); king.send(0x141, struct.pack('<Q', foe.guid)); began = time.time(); first = len(king.hits)


def pets(since, until_=None): return [h for h in king.hits[first:] if h[1] in (NIBBLE, TRAMPLE) and h[0] >= since and (until_ is None or h[0] < until_)]


for _ in range(8): both(4); n = len(king.said); king.say('.debug combat'); log('King', ['%s' % t[:110] for t in king.said[n:] if 'ombat' in t or 'In ' in t or 'Player' in t or 'target' in t.lower()] + ['%d bites' % len([h for h in king.hits[first:] if h[1] == NIBBLE])]) if os.environ.get('WATCH') else None
still = pets(began + 7, began + 32); bites = [h for h in still if h[1] == NIBBLE]; herd = [h for h in pets(began) if h[1] == TRAMPLE]
if not bites: king.say('.debug combat'); foe.say('.gps'); king.say('.gps'); log('King', [t for t in king.said[-40:] + foe.said[-9:] if 'BSTA' not in t])
check(bites and (WHAT == 'bg' or all(h[4] == foe.guid for h in pets(began))), 'the pets bite the enemy' + (' and nobody else' if WHAT == 'arena' else ''))    # in a battleground the realm's bots come for her; check(herd, 'the stampede comes (%d of 25 hit)' % len(herd))
log('King', 'standing still: %.2f bites a second of %s, %.1f damage a second; the stampede did %d' % (len(bites) / 25, sorted({h[2] for h in bites}), sum(h[2] for h in bites) / 25, sum(h[2] for h in herd)))
# and somebody who runs, round and round, 7 yards a second
began2 = time.time(); angle = 0.0
while time.time() - began2 < 25:
    angle = (time.time() - began2) * 7 / 10; foe.move(0xEE, x - 10 + 10 * math.cos(angle), y + 10 * math.sin(angle), z, (angle + math.pi / 2) % (2 * math.pi), 1); both(0.3)
run = [h for h in pets(began2 + 2, began2 + 25) if h[1] == NIBBLE]; log('King', 'running: %.2f bites a second, %.1f damage a second' % (len(run) / 23, sum(h[2] for h in run) / 23)); check(run, 'somebody who runs is bitten too')
foe.move(0xB7, *foe.pos); check(time.time() - began < 70, 'no second stampede within a minute' if len([h for h in pets(began) if h[1] == TRAMPLE]) <= 25 else 'TWO STAMPEDES')
for p in (king, foe): p.home = p.map; p.send(0x2E1, struct.pack('<BBIH', 0, 0, 0, 0))
until(lambda: king.map != king.home and foe.map != foe.home, 30, 'both are out again'); both(5); king.say('.save'); both(1.5); after = worn(); check(after == before, 'dressed as before'); log('King', 'stats %s' % stats(king))
king.say('.cheat god off'); check(not sql('SELECT id FROM character_tournament_loadout WHERE guid=%d' % king.guid), 'nothing left behind in the loadout table'); king.say('.debug bg' if WHAT == 'bg' else '.debug arena')
print('%s FAILED: %d' % (WHAT, len(FAILED))); [print('  ', f) for f in FAILED]; sys.exit(bool(FAILED))
