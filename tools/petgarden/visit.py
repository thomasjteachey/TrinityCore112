#!/usr/bin/env python3
"""Two scripted players in the Pet Garden of the private test realm, without a game client: one invites, the other comes, they send their
pets against each other, and both go home. Speaks the 3.3.5 world protocol; runs on the game box beside the realm (qa_run.ps1, part "visit").

  visit.py <world port> <guid of the host> <guid of the guest>    reads two lines "account session-key-in-hex" from stdin

The accounts exist for this run only and have no password; visit.sh makes them with a random session key and removes them again."""
import hashlib, hmac, math, os, re, socket, struct, subprocess, sys, time, zlib

T0 = time.time(); FAILED = []
def log(who, text): print('%6.1f %-6s %s' % (time.time() - T0, who, text), flush=True)
def check(ok, text):
    log('CHECK', ('ok   ' if ok else 'FAIL ') + text)
    if not ok: FAILED.append(text)
    return ok


class Rc4:
    def __init__(self, key):
        s, j = list(range(256)), 0
        for i in range(256): j = (j + s[i] + key[i % len(key)]) & 255; s[i], s[j] = s[j], s[i]
        self.s, self.i, self.j = s, 0, 0; self.run(bytes(1024))

    def run(self, data):
        s, i, j, out = self.s, self.i, self.j, bytearray()
        for b in data:
            i = (i + 1) & 255; j = (j + s[i]) & 255; s[i], s[j] = s[j], s[i]; out.append(b ^ s[(s[i] + s[j]) & 255])
        self.i, self.j = i, j; return bytes(out)


def packed(data, at):
    mask, guid = data[at], 0; at += 1
    for k in range(8):
        if mask >> k & 1: guid |= data[at] << 8 * k; at += 1
    return guid, at


def pack(guid):
    b = struct.pack('<Q', guid); return bytes([sum(1 << k for k in range(8) if b[k])]) + bytes(x for x in b if x)


class Player:
    def __init__(self, label, port, account, key, guid):
        self.label, self.guid, self.account = label, guid, account
        self.sock = socket.create_connection(('127.0.0.1', port)); self.buffer, self.crypt = b'', None
        self.map, self.pos, self.lines, self.said, self.units, self.going, self.menu, self.inworld = None, None, [], [], {}, {}, None, False; self.things, self.names, self.kinds = {}, {}, {}
        self.head = None; key = bytes.fromhex(key)
        op, data = self.packet(10); assert op == 0x1EC, hex(op)
        seed, mine = data[4:8], os.urandom(4)
        digest = hashlib.sha1(account.encode() + bytes(4) + mine + seed + key).digest()
        self.send(0x1ED, struct.pack('<II', 12340, 0) + account.encode() + b'\0' + struct.pack('<I', 0) + mine + struct.pack('<IIIQ', 0, 0, REALM, 0) + digest + struct.pack('<I', 0))
        mac = lambda k: hmac.new(bytes.fromhex(k), key, hashlib.sha1).digest()
        self.crypt = Rc4(mac('CC98AE04E897EACA12DDC09342915357')), Rc4(mac('C2B3723CC6AED9B5343C53EE2F4367CE'))
        self.wait(lambda: 0x1EE in self.seen, 15, 'login accepted'); self.send(0x37); self.wait(lambda: 0x3B in self.seen, 10, 'character list')
        self.send(0x3D, struct.pack('<Q', guid)); self.wait(lambda: self.inworld, 30, 'in the world')

    seen = property(lambda self: self.__dict__.setdefault('_seen', set()))

    def send(self, op, body=b''):
        head = struct.pack('>H', len(body) + 4) + struct.pack('<I', op)
        self.sock.sendall((self.crypt[1].run(head) if self.crypt else head) + body)

    def packet(self, seconds):
        """the next packet, or None"""
        end = time.time() + seconds
        while True:
            if self.head is None and len(self.buffer) >= 4:
                h = self.crypt[0].run(self.buffer[:4]) if self.crypt else self.buffer[:4]; self.buffer = self.buffer[4:]
                self.head = h
            if self.head is not None:
                if self.head[0] & 0x80 and len(self.head) == 4:
                    if len(self.buffer) >= 1: self.head += self.crypt[0].run(self.buffer[:1]); self.buffer = self.buffer[1:]
                h = self.head; big = bool(h[0] & 0x80)
                if not big or len(h) == 5:
                    size = (h[0] & 0x7F) << 16 | h[1] << 8 | h[2] if big else h[0] << 8 | h[1]
                    op = struct.unpack('<H', h[-2:])[0]
                    if len(self.buffer) >= size - 2:
                        data = self.buffer[:size - 2]; self.buffer = self.buffer[size - 2:]; self.head = None; return op, data
            left = end - time.time()
            if left <= 0: return None
            self.sock.settimeout(left)
            try: more = self.sock.recv(65536)
            except (socket.timeout, TimeoutError): return None
            if not more: raise SystemExit('%s: the server closed the connection' % self.label)
            self.buffer += more

    def pump(self, seconds=0.0):
        end = time.time() + seconds
        while True:
            p = self.packet(max(0.001, end - time.time()))
            if p: self.handle(*p)
            elif time.time() >= end: return

    def handle(self, op, d):
        self.seen.add(op)
        if op == 0x236: self.map, *self.pos = struct.unpack_from('<I4f', d); self.inworld = True
        elif op == 0x390: self.send(0x391, d[:4] + struct.pack('<I', int(time.time() * 1000) & 0xffffffff))
        elif op == 0x3E:
            self.map, *self.pos = struct.unpack_from('<I4f', d); self.units, self.going, self.things = {}, {}, {}; self.menu = None; self.send(0xDC); log(self.label, 'now on map %d at %.1f %.1f' % (self.map, *self.pos[:2]))
        elif op == 0xC7:
            guid, at = packed(d, 0)
            if guid == self.guid: self.send(0xC7, pack(guid) + struct.pack('<II', struct.unpack_from('<I', d, at)[0], 0))
        elif op == 0x96:
            i = d.find(b'CCGAME\tPETG:')
            if i >= 0:
                line = d[i + 12:d.index(0, i)].decode(); self.lines.append(line)
                if not line.startswith('STAT'): log(self.label, line)
            else:
                texts = [t.decode('utf8', 'replace') for t in re.findall(rb"[\x20-\x7e]{10,}", d[5:])]
                self.said += texts
                if self.map == 1700 or 'garden' in ' '.join(texts).lower():
                    for t in texts: log(self.label, '"%s"' % t[:180])
        elif op == 0x53: self.names[struct.unpack_from('<I', d)[0]] = d[4:d.index(0, 4)].decode()
        elif op == 0x61 and len(d) > 5: self.kinds[struct.unpack_from('<I', d)[0]] = d[4:d.index(0, 4)].decode()
        elif op == 0xAA and len(d) >= 8: self.things.pop(struct.unpack_from('<Q', d)[0], None); self.units.pop(struct.unpack_from('<Q', d)[0], None)
        elif op == 0x17D:
            guid, _, text, n = struct.unpack_from('<QIII', d); at = 20; self.menu = (guid, [])
            for _ in range(n):
                k, _, coded, _ = struct.unpack_from('<IBBI', d, at); at += 10
                e = d.index(0, at); t = d[at:e].decode(); at = d.index(0, e + 1) + 1; self.menu[1].append((k, t))
        elif op == 0xDD:    # it starts to walk: from here
            guid, at = packed(d, 0)
            if guid in self.units:
                start = struct.unpack_from('<3f', d, at + 1); kind = d[at + 17]; at += 18 + {2: 12, 3: 8, 4: 4}.get(kind, 0)
                self.units[guid] = start
                if kind != 1:
                    flags, ms = struct.unpack_from('<II', d, at)
                    if not flags & 0x200800: self.going[guid] = self.path(start, d, at + 8, flags & 0x42000), time.time(), max(ms, 1) / 1000
                else: self.going.pop(guid, None)
        elif op in (0xA9, 0x1F6):
            self.objects(zlib.decompress(d[4:]) if op == 0x1F6 else d)

    def objects(self, d):
        # creatures as they come into sight: create block, packed guid, type 3, flags, movement with the position
        for m in re.finditer(rb'[\x02\x03]', d):
            try:
                guid, at = packed(d, m.start() + 1)
                if guid >> 48 == 0xF110 and d[at] == 5 and struct.unpack_from('<H', d, at + 1)[0] & 0x140: self.things[guid] = struct.unpack_from('<3f', d, at + (4 if d[at + 2] & 1 else 3))    # after an empty transport
                if guid >> 48 != 0xF130 or d[at] != 3: continue
                flags = struct.unpack_from('<H', d, at + 1)[0]
                if not flags & 0x20: continue
                x, y, z = struct.unpack_from('<3f', d, at + 3 + 10); self.units[guid] = (x, y, z)
            except (IndexError, struct.error): pass

    def wait(self, test, seconds, what):
        end = time.time() + seconds
        while not test():
            if time.time() > end: return check(False, '%s: %s' % (self.label, what))
            self.pump(0.05)
            for other in PLAYERS:
                if other is not self: other.pump(0.0)
        return check(True, '%s: %s' % (self.label, what))

    def walk(self, x, y, z):
        self.send(0x26A, struct.pack('<Q', self.guid))    # it is the character this client moves
        self.send(0xEE, pack(self.guid) + struct.pack('<IHI4fI', 0, 0, int(time.time() * 1000) & 0xffffffff, x, y, z, 0, 0))

    @staticmethod
    def path(start, d, at, curve):
        """all points of a walk: the last one in full, those between packed as quarters of a yard from the middle (MovementPacketBuilder.cpp)"""
        n = struct.unpack_from('<I', d, at)[0]; end = struct.unpack_from('<3f', d, at + 4); points = [start]
        if curve: return points + [struct.unpack_from('<3f', d, at + 4 + 12 * k) for k in range(n)]       # in the air: a smooth curve, every point in full
        signed = lambda v, bits: v - (1 << bits) if v >> bits - 1 else v
        for k in range(n - 1):
            v = struct.unpack_from('<I', d, at + 16 + 4 * k)[0]; off = signed(v & 0x7FF, 11) / 4, signed(v >> 11 & 0x7FF, 11) / 4, signed(v >> 22, 10) / 4
            points.append(tuple((p + q) / 2 - o for p, q, o in zip(start, end, off)))
        return points + [end]

    def where(self, guid):
        """where it is now on its way"""
        if guid not in self.going: return self.units[guid]
        points, since, long = self.going[guid]; steps = [math.dist(p, q) for p, q in zip(points, points[1:])]; left = min(1, (time.time() - since) / long) * sum(steps)
        for p, q, step in zip(points, points[1:], steps):
            if left <= step: return tuple(a + (b - a) * (left / step if step else 1) for a, b in zip(p, q))
            left -= step
        return points[-1]

    def talk(self, entry, mine=None):
        """opens the menu of the creature, standing beside it"""
        end = time.time() + 15
        while time.time() < end:
            for guid in [g for g in self.units if g >> 24 & 0xFFFFFF == entry]:
                self.menu = None; self.walk(*self.where(guid)); self.send(0x17B, struct.pack('<Q', guid)); self.pump(0.4)
                if self.menu and (mine is None or mine == any(t.startswith('Run:') for _, t in self.menu[1])): return [t for _, t in self.menu[1]]
            self.pump(0.1)
        log(self.label, 'nothing of %d answers; known: %s' % (entry, [(hex(g), [round(v) for v in self.where(g)]) for g in self.units if g >> 24 & 0xFFFFFF == entry])); return None

    def pick(self, words, code=None):
        guid, options = self.menu or (0, []); k = next((k for k, t in options if words in t), None)
        if not check(k is not None, '%s: "%s" is in the menu %s' % (self.label, words, '' if k is not None else [t for _, t in options])): return False
        self.menu = None; self.send(0x17C, struct.pack('<QII', guid, 0, k) + ((code.encode() + b'\0') if code is not None else b'')); self.pump(0.6); return True

    def ask(self, request): self.send(0x95, struct.pack('<II', 7, 0xffffffff) + b'x\0' + ('CCGAMEREQ\tPETG:' + request).encode() + b'\0')

    def use(self, entry):
        guid = next((g for g in self.things if g >> 24 & 0xFFFFFF == entry), None)
        if not check(guid is not None, '%s: object %d is here' % (self.label, entry)): return
        x, y, z = self.things[guid]; self.walk(x + 2.5, y + 1.5, z + .3); self.send(0xB1, struct.pack('<Q', guid)); self.pump(0.6)

    def name(self, guid, number):
        self.send(0x52, struct.pack('<IQ', number, guid)); self.pump(0.5); return self.names.get(number)

    def kind(self, entry):
        if entry not in self.kinds: self.send(0x60, struct.pack('<IQ', entry, 0)); self.pump(0.15)
        return self.kinds.get(entry)

    def touch(self, guid): self.walk(*self.where(guid)); self.send(0x17B, struct.pack('<Q', guid)); self.pump(0.25)

    def heard(self, pattern, since=0): return any(re.search(pattern, t) for t in self.said[since:])
    def told(self, pattern, since=0): return any(re.search(pattern, t) for t in self.lines[since:])


REALM = int(os.environ.get('REALM', '8')); WHAT = os.environ.get('WHAT', ''); PLAYERS = []    # quick: not the battle, the race and the drills; logout: only logging out and in again; day: only the shrine's one addon a day
KEEPER, MURLOC, CAT, SHRINE = 925700, 15186, 7385, 925706


SKILLS = 'Run', 'Swim', 'Fly', 'Power', 'Stamina'
DRILLS = {'Laps around the meadow': (0, 3), 'Lengths in the pond': (1, 0), 'Jump off the ledge': (2, 4), 'Climbs up the cliff': (3, 2), 'Walk the long way round': (4, 1)}    # raises, lowers


def skills(menu): return [int(re.search(r': (\d+)', next(t for t in menu if t.startswith(n + ':'))).group(1)) for n in SKILLS]


def train(host):
    """two pets at once through all five drills; the murloc does three and is worn out after them"""
    plan = {MURLOC: ['Climbs up the cliff', 'Laps around the meadow', 'Lengths in the pond'], CAT: ['Walk the long way round', 'Jump off the ledge']}    # each later one costs what an earlier one gave
    name = {MURLOC: 'Murky', CAT: "Sir Purr-O'Neil"}; gifted = {MURLOC: (1, 3)}; now, was, high = {}, {}, {}; moods = {MURLOC: [], CAT: []}; lost = 0
    for pet in plan:
        menu = host.talk(pet, mine=True); check(menu and any(t == 'Train! (rested)' for t in menu), '%s is rested: %s' % (name[pet], menu)); was[pet] = skills(menu)
    end = time.time() + 200
    while (any(plan.values()) or now) and time.time() < end:
        for pet in plan:
            if pet not in now and plan[pet]:
                drill = plan[pet].pop(0); host.talk(pet, mine=True); host.pick('Train!'); line = next((t for _, t in (host.menu or (0, []))[1] if t.startswith(drill)), None)
                up, down = DRILLS[drill]; gain = 9 if up in gifted.get(pet, ()) else 6
                want = '%s: %s +%d' % (drill, SKILLS[up], gain) + (', %s -%d' % (SKILLS[down], min(2, was[pet][down])) if was[pet][down] else '')
                if pet in gifted: check(line == want, 'the menu says "%s"' % line)
                since = len(host.said); host.pick(drill); now[pet] = drill, since, time.time(), line; high[pet] = 0
        host.pump(0.3); [p.pump(0.0) for p in PLAYERS if p is not host]
        for pet, (drill, since, began, line) in list(now.items()):
            high[pet] = max([high[pet]] + [host.where(g)[2] for g in host.units if g >> 24 & 0xFFFFFF == pet])
            told = next((m for m in (re.match(re.escape(name[pet]) + r' (did great!|did well\.|was too tired to do well\.) (\w+) (\d+) -> (\d+)(?:, (\w+) (\d+) -> (\d+))?\. It is ([\w ]+) now\.', t) for t in host.said[since:]) if m), None)
            if not told: continue
            del now[pet]; up, down = DRILLS[drill]; how, a, a0, a1, b, b0, b1, mood = told.groups(); gain = int(re.search(r'\+(\d+)', line).group(1))
            gain = {'did great!': gain * 3 // 2, 'did well.': gain}.get(how, gain // 2); moods[pet].append(mood)
            check(a == SKILLS[up] and int(a0) == was[pet][up] and int(a1) == min(100, int(a0) + gain), '%s after %d s: %s' % (drill, time.time() - began, told.group(0))); was[pet][up] = int(a1)
            low = min(2, was[pet][down]); check((b == SKILLS[down] and int(b0) - int(b1) == low) if low else b is None, 'and what it costs'); was[pet][down] -= low; lost += low > 0
            if drill in ('Jump off the ledge', 'Climbs up the cliff'): check(high[pet] > 8, 'it was up there: %.1f' % high[pet])
    check(not now and not any(plan.values()), 'all drills are done'); check(lost == 3, 'three of them cost something: %d' % lost)
    check(moods == {MURLOC: ['a little tired', 'tired', 'worn out'], CAT: ['a little tired', 'tired']}, 'it tires them: %s' % moods)
    menu = host.talk(MURLOC, mine=True); check('Train! (worn out)' in menu and skills(menu) == was[MURLOC], 'the murloc is worn out, its skills are %s' % skills(menu))
    host.pick('Train!'); rest = [t for _, t in (host.menu or (0, []))[1]]; check(any(re.search(r'worn out and needs a rest.* in about \d+ minutes', t) for t in rest) and len(rest) == 2, 'it does not train: %s' % rest)
    return was


def wakes_a_day(count):
    """how many the private realm wakes a day from now on; whoever changes it sets it back to 1, the parts after this one count on that"""
    path = os.path.expanduser('~/wow/servers/tc-rtstest/etc/worldserver.conf')
    with open(path) as f: lines = [l for l in f if not l.startswith('Centurion.PetGarden.WakesADay')]
    with open(path, 'w') as f: f.write(''.join(lines).rstrip('\n') + '\nCenturion.PetGarden.WakesADay = %d\n' % count)
    subprocess.run(['bash', os.path.expanduser('~/wow/tools/tanaris-setup/testrealm.sh'), 'cmd', 'reload config'], stdout=subprocess.DEVNULL, timeout=40)


def shrine(host, guest):
    """one addon a day, the same pet for both, nothing for a name that is none"""
    host.use(SHRINE); check(host.told(r'^SHRINE:1$') and not host.told('^WOKE'), 'one to wake, none awake yet')
    for bad in ('', 'a^b', 'x' * 65, 'a|b'): host.ask('WAKE:' + bad)
    host.pump(0.8); check(not host.told('^WAKES'), 'a name that is none wakes nothing')
    since = len(host.said); host.ask('WAKE:Recount'); host.wait(lambda: host.told('^WAKES'), 5, 'Recount wakes'); first = next(l for l in host.lines if l.startswith('WAKES'))
    addon, name, kind, creature, rarity, glow, finder, more = first[6:].split('^'); check(925800 <= int(creature) < 926300 and kind.startswith('Little ') and rarity in '012', 'one that only the shrine has'); check((addon, name, finder, more) == ('Recount', 'Recount', '', '0') and host.heard('first one ever to wake it', since), 'a new one: %s' % first)
    n = len(host.lines); host.ask('WAKE:recount'); host.pump(0.8); check(not host.told('^WAKES', n), 'not twice')
    since, n = len(host.said), len(host.lines); host.ask('WAKE:Auctionator'); host.pump(0.8); check(host.heard('Come back tomorrow', since) and not host.told('^WAKES', n), 'a second one the same day has to wait')
    host.use(SHRINE); check(host.told(r'^SHRINE:0$', n), 'the window says that it is used up')
    # (the rest of the visit takes three of the shrine's pets)
    wakes_a_day(3); host.pump(0.5); host.ask('WAKE:Prat-3.0_Libraries'); host.pump(0.8); host.ask('WAKE:Blizzard_GuildBankUI'); host.pump(0.8)
    names = [l[6:].split('^')[1] for l in host.lines if l.startswith('WAKES')]; check(names == ['Recount', 'Prat-3.0', 'Guild Bank'], 'their names: %s' % names)
    kinds = [l.split('^')[3] for l in host.lines if l.startswith('WAKES')]; check(len(set(kinds)) == 3, 'three addons, three kinds: %s' % kinds)
    guest.pump(0.5); n = len(guest.lines); guest.ask('WAKE:RECOUNT'); guest.wait(lambda: guest.told('^WAKES', n), 5, 'the guest has it too'); same = next(l for l in guest.lines[n:] if l.startswith('WAKES'))
    check(same.split('^')[1:6] == first.split('^')[1:6] and same.split('^')[6] == os.environ['HOST_NAME'], 'the same pet, and who was first: %s' % same)
    guest.use(SHRINE); check(guest.told(r'^SHRINE:2$', n) and guest.told(r'^WOKE:Recount\^Recount', n), 'the window of the guest knows it'); wakes_a_day(1)
    here = [g for g in host.units if g >> 24 & 0xFFFFFF == int(creature)]; names = {host.name(g, 0x80000000 | k) for k, g in enumerate(here)}; check('Recount' in names, 'it answers to its name: %s' % names)
    menu = host.talk(int(creature), mine=True); check(menu and len(menu) == 13 and all(v <= 30 for v in skills(menu)) and sum('gifted' in t for t in menu) == 2, 'it is a pet like the others: %s' % menu)
    return {l[6:].split('^')[1]: int(l[6:].split('^')[3]) for l in host.lines if l.startswith('WAKES')}


def named(player, entry):
    here = [g for g in player.units if g >> 24 & 0xFFFFFF == entry]; return [player.name(g, 0x80000100 | k) for k, g in enumerate(here)]


def nicknames(host, guest, woken):
    """only names that are names, everybody sees them, and they stay"""
    for bad in ('x', '12345', 'Two  Spaces', "Trailing-", 'a' * 17, "x';--", '|cffff0000Red|r', 'Fuck', 'Mr Sh-it'):
        since = len(host.said); host.talk(CAT, mine=True); host.pick('Give it a name', bad); check(host.heard('does not listen to that', since), 'no name: %s' % bad)
    since = len(host.said); host.talk(CAT, mine=True); host.pick('Give it a name', " sir Purr-O'Neil "); check(host.heard("Bombay Cat listens to the name Sir Purr-O'Neil now", since), 'a name'); guest.pump(1)
    for p in (host, guest): names = named(p, CAT); check("Sir Purr-O'Neil" in names and len(names) == 2, '%s sees it: %s' % (p.label, names))
    menu = host.talk(CAT, mine=True); check(menu and menu[-1] == 'Call it something else.' and len(menu) == 13, 'it can have another')
    host.talk(KEEPER); host.pick('choose which of my pets'); check(any(t.startswith("Sir Purr-O'Neil, Bombay Cat") for _, t in host.menu[1]), 'the list knows it: %s' % [t for _, t in host.menu[1]])
    last = list(woken.values())[0]; host.talk(last, mine=True); host.pick('Give it a name', 'Biscuit'); host.talk(last, mine=True); since = len(host.said); host.pick('Call it something else', ''); check(host.heard('Biscuit is called Recount again', since), 'and it can have its own back')


def cards(host, since=0): return [dict(zip(('name', 'creature', 'place', 'day', 'story', 'brings'), l[5:].split('^'))) for l in host.lines[since:] if l.startswith('CARD')]


def send(host, pet, place):
    host.talk(pet, mine=True); host.pick('Go on an expedition'); options = [t for _, t in (host.menu or (0, []))[1]]
    if any(place in t for t in options): host.pick(place)
    return options


def expeditions(host, woken):
    """an hour takes no time on this realm: they come back as soon as they are gone"""
    since = len(host.lines); pets = [MURLOC, CAT, *woken.values()]; places = 'The coral shore: 2 hours', 'The jungle hills: 4 hours', 'The cloud isles: 8 hours'
    said = len(host.said)
    for pet, place in zip(pets, places): check(any(place in t for t in send(host, pet, place)), 'sent to %s' % place[:-9])
    check(sum(1 for t in host.said[said:] if ' sets off for ' in t) == 3, 'three set off')
    full = send(host, pets[3], places[0]); check(any('are away already' in t for t in full) or len(cards(host, since)) > 0, 'a fourth has to wait: %s' % full)
    host.wait(lambda: len(cards(host, since)) >= 3, 40, 'all three are back')
    for round_ in range(3):
        n = len(host.lines)
        for pet, place in zip(pets, places): send(host, pet, place)
        host.wait(lambda: len(cards(host, n)) >= 3, 40, 'and again')
    got = cards(host, since); found = [c['brings'] for c in got if 'for your garden' in c['brings']]; check(len(got) in (12, 13) and all(c['story'].startswith(c['name']) for c in got), '%d cards' % len(got))
    for c in got: log('CARD', '%(place)s %(day)s %(story)s | %(brings)s' % c)
    host.pump(1); put = {g >> 24 & 0xFFFFFF for g in host.things if 925710 <= g >> 24 & 0xFFFFFF <= 925721}; check(len(put) == len(found) > 0 or len(put) == 12 and not found, 'what they found stands here: %s of %s' % (sorted(put), found))
    return put


def play(host, words):
    host.talk(KEEPER); host.pick('Let us play a game!'); menu = [t for _, t in (host.menu or (0, []))[1]]; host.pick(words); return menu


def score(host, game, points, seconds, wanted):
    """a window game that lasts so long: what the realm says to the score"""
    n = len(host.lines); host.ask('PLAY:%d' % game); host.pump(seconds); host.ask('SCORE:%d^%d' % (game, points)); host.pump(0.6)
    got = next((l[7:] for l in host.lines[n:] if l.startswith('SCORED:')), None); check(host.told('^GAME:%d' % game, n) and re.fullmatch(wanted or 'None', str(got)) is not None, 'game %d, %d points after %d s: %s' % (game, points, seconds, got))


def games(host, guest):
    """hide and seek for both, the barrels, and what the realm believes of the games in the client's window"""
    menu = play(host, 'Hide and seek'); check(len(menu) == 7 and sum('3 fruit and 9 silver to win' in t for t in menu) == 6, 'six games: %s' % menu)
    host.pump(1.5); guest.pump(1); said = len(host.said), len(guest.said); start = time.time(); find = lambda: next((m[1] for m in (re.search(r'Find ([^!]+)!', t) for t in reversed(host.said)) if m), None)
    old = None; found = 0; wrong = False
    while time.time() - start < 100 and not host.heard('You found them all!', said[0]):
        name = find(); guid = next((g for g in list(host.units) if g >> 24 & 0xFFFFFF not in (KEEPER, 925711) and host.kind(g >> 24 & 0xFFFFFF) == name and g not in (old,)), None)
        if not guid: host.pump(0.3); guest.pump(0.1); continue
        if not wrong:
            other = next(g for g in host.units if g != guid and g >> 24 & 0xFFFFFF not in (KEEPER, MURLOC, CAT) and math.dist(host.units[g], host.units[guid]) > 3); host.touch(other); wrong = True; check(find() == name, 'another one does not count')
        who = (host, guest)[found % 3 == 2]; who.touch(guid); old = guid; found += 1; host.pump(0.2); guest.pump(0.1)
    check(host.heard('You found them all!', said[0]), 'found %d in %d s' % (found, time.time() - start)); host.pump(1); guest.pump(1)
    mine, theirs = (next((int(m[1]) for m in (re.search(r'You found (\d+) of them', t) for t in p.said[k:]) if m), 0) for p, k in zip((host, guest), said)); check(mine + theirs == found and theirs > 3, 'each has their own: %d and %d' % (mine, theirs))
    check(host.heard('You win ', said[0]) and guest.heard('You win ', said[1]), 'and their own fruit')
    # the barrels: right, right, wrong
    said = len(host.said); before = set(host.units); play(host, 'Three barrels'); host.pump(1.2); barrels = [g for g in host.units if g >> 24 & 0xFFFFFF == 925711]; player = [g for g in host.units if g not in before and g not in barrels]; check(len(barrels) == 3 and len(player) == 1, '%d barrels and a pet' % len(barrels))
    for round_ in (1, 2, 3):
        after = len(host.said); holds = None; end = time.time() + 20
        while time.time() < end and not host.heard('Which one is it in', after):
            host.pump(0.1); guest.pump(0.0)
            pet = [g for g in player if g in host.units and any(math.dist(host.where(g)[:2], host.where(b)[:2]) < 1.0 for b in barrels)]    # the last one it is at before it is gone
            if pet: holds = min(barrels, key=lambda b: math.dist(host.where(pet[0])[:2], host.where(b)[:2]))
        if not check(holds is not None and host.heard('Which one is it in', after), 'round %d: it is in one of them' % round_): break
        after = len(host.said); guest.touch(holds); host.pump(0.3); check(not host.heard('Right|No, it was', after), 'nobody else can answer') if round_ == 1 else None
        host.touch(holds if round_ < 3 else next(b for b in barrels if b != holds)); check(host.heard('Right! Once more' if round_ < 3 else 'No, it was in another', after), 'round %d answered' % round_)
    host.wait(lambda: host.heard('You got it right 2 times', said), 8, 'two right'); check(host.heard('You win 1 ', said), 'one fruit'); host.pump(0.5); check(not any(g >> 24 & 0xFFFFFF == 925711 for g in host.units), 'the barrels are put away')
    # the windows: a score that cannot be, one of a game that is not played, one that comes twice, and the prize of the day
    n = len(host.lines); host.ask('SCORE:5^6'); host.pump(0.5); check(not host.told('^SCORED', n), 'nothing for a game that was never begun')
    score(host, 5, 6, 1, None); score(host, 5, 60, 5, None); score(host, 5, 151, 4, None); score(host, 5, 6, 4, r'5\^6\^6\^1 .+'); n = len(host.lines); host.ask('SCORE:5^7'); host.pump(0.5); check(not host.told('^SCORED', n), 'a game is over once')
    score(host, 5, 5, 4, r'5\^5\^6\^'); score(host, 5, 15, 6, r'5\^15\^15\^1 .+'); score(host, 3, 24, 9, None); score(host, 3, 16, 9, r'3\^16\^16\^(3|2 .+, 1|1 .+, 2|1 .+, 1 .+, 1) .+'); score(host, 6, 0, 2, r'6\^0\^0\^')
    menu = play(host, 'Memory'); check(any('Your best: 16.' in t and 'to win' not in t for t in menu) and any('Your best: 15.' in t and '(1 fruit and 3 silver to win)' in t for t in menu), 'the menu knows: %s' % menu)


def relog(player, port, key, guid):
    """the connection is gone in the middle of the garden; whoever comes back is where they were"""
    was = player.pos[:2]; player.sock.close(); PLAYERS.remove(player); time.sleep(1.5); new = Player(player.label, port, *key, guid); PLAYERS.append(new)
    check(new.map == 1700, '%s: logs in where it logged out: map %d at %.0f %.0f' % (new.label, new.map, *new.pos[:2])); new.pump(3); return new


def sql(text): return subprocess.run(['mysql', '--defaults-file=' + os.path.expanduser('~/itemforge/my.cnf'), '-N', '-B', 'rtstest_characters', '-e', text], capture_output=True, text=True, timeout=20, check=True).stdout.strip()


def leave(player, guid, other):
    """a proper logout, until the character is saved and gone"""
    away = lambda: sql('SELECT online FROM characters WHERE guid=%d' % guid) == '0'
    player.send(0x4B); end = time.time() + 75
    while not away() and time.time() < end: player.pump(0.5); other.pump(0.3)
    check(away(), '%s: logged out' % player.label); player.sock.close(); PLAYERS.remove(player)


def days(port, keys, one, host, guest):
    """one addon a day: logging out and in again does not bring another, the next day does"""
    def left(count, what):
        n = len(host.lines); host.use(SHRINE); host.pump(0.5); check(host.told('^SHRINE:%d$' % count, n), what)
    def wake(addon, works, what):
        said, n = len(host.said), len(host.lines); host.ask('WAKE:' + addon); host.pump(1)
        check(bool(host.told('^WAKES:' + addon, n)) == works and bool(host.heard('Come back tomorrow', said)) != works, what)
    left(1, 'one to wake today'); wake('Questie', True, 'the first wakes'); left(0, 'none left'); wake('Omen', False, 'the second does not')
    host = relog(host, port, keys[0], one); left(0, 'none left after logging in again'); wake('Omen', False, 'and the second still does not')
    # it woke yesterday
    leave(host, one, guest); sql('UPDATE pet_garden_pet SET since = since - 86400 WHERE guid = %d AND since > 0' % one)
    host = Player('host', port, *keys[0], one); PLAYERS.append(host); host.pump(3); n = len(host.lines)
    left(1, 'the next day: one to wake'); check(host.told(r'^WOKE:Questie\^', n), 'the one of yesterday is still there')
    wake('Omen', True, 'the second wakes now'); left(0, 'none left again'); wake('Skada', False, 'the third has to wait')


def logouts(port, keys, one, two, host, guest):
    """whoever logs out in a garden comes back to it, and never to one they have not been in"""
    hosts = lambda player: any('invite' in t for t in player.talk(KEEPER) or [])
    host.talk(KEEPER); host.pick('invite', os.environ['GUEST_NAME'])
    if not guest.wait(lambda: guest.told('^INVITE:'), 5, 'got the invitation'): return
    garden = int(re.match(r'INVITE:(\d+)', next(l for l in guest.lines if l.startswith('INVITE')))[1])
    # the guest logged out in another garden long ago, and its number is that of the host's now
    # (a proper logout: a lost connection stays in the world for a minute, and then saves its own place over this one)
    leave(guest, two, host)
    sql('UPDATE characters SET map=1700, instance_id=%d, position_x=%f, position_y=%f, position_z=%f WHERE guid=%d' % (garden, *host.pos[:3], two)); said = len(host.said)
    guest = Player('guest', port, *keys[1], two); PLAYERS.append(guest); guest.pump(3); host.pump(1)
    check(guest.map == 1700 and hosts(guest) and not host.heard('comes to visit', said), 'with the number of a garden it was never in it gets one of its own: map %d' % guest.map)
    guest.talk(KEEPER); guest.pick('Take me back'); guest.wait(lambda: guest.map != 1700, 15, 'outside again'); guest.pump(1)
    # a guest and then the host, each while the other stays
    guest.ask('ACCEPT:%d' % garden); guest.wait(lambda: guest.map == 1700, 15, 'in the garden of the host'); guest.pump(3); host.pump(1)
    said = len(host.said); guest = relog(guest, port, keys[1], two); host.wait(lambda: host.heard('comes to visit', said), 5, 'the guest is back in the same garden'); check(not hosts(guest), 'and still a guest')
    said = len(guest.said); host = relog(host, port, keys[0], one); guest.wait(lambda: guest.heard('comes to visit', said), 5, 'the host is back in the same garden'); check(hosts(host), 'and still the host')
    # nobody else is in it
    guest.talk(KEEPER); guest.pick('Take me back'); guest.wait(lambda: guest.map != 1700, 15, 'the guest goes home')
    host = relog(host, port, keys[0], one); check(hosts(host), 'back in its garden although it stood empty')
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map != 1700, 15, 'outside again')


def contests(host, guest):
    # the ring: host's murloc against guest's cat
    since = len(host.lines), len(guest.lines)
    host.talk(MURLOC, mine=True); host.pick('Battle!'); host.pick('A friendly battle'); guest.pump(1)
    guest.talk(CAT, mine=True); guest.pick('Battle!'); guest.pick('Step into the ring')
    host.wait(lambda: host.told(r'^RING:3\^1', since[0]), 40, 'commands the first'); guest.wait(lambda: guest.told(r'^RING:3\^2', since[1]), 5, 'commands the second')
    end = time.time() + 95; n = 0
    while time.time() < end and not host.told('^END', since[0]):
        host.ask('MOVE:%d' % (3 if n == 2 else 1)); guest.ask('MOVE:%d' % (2 if n % 3 == 0 else 1)); n += 1; host.pump(0.6); guest.pump(0.6)
    check(host.told('^END', since[0]) and guest.told('^END', since[1]), 'the battle ended for both')
    stats = [l for l in host.lines[since[0]:] if l.startswith('STAT')]; check(len(stats) > 20, '%d reports, last %s' % (len(stats), stats[-1:]))
    host.wait(lambda: host.told('^RING:0', since[0]), 12, 'the ring is free'); guest.pump(1)
    # the race: both in one
    heard = len(host.said)
    host.talk(CAT, mine=True); host.pick('Race!'); host.pick('A friendly race: Meadow Dash')
    guest.talk(MURLOC, mine=True); guest.pick('Race!'); guest.pick('Join the Meadow Dash')
    host.wait(lambda: host.heard('The finish:', heard), 80, 'the race is over'); board = next((t for t in host.said[heard:] if 'The finish:' in t), '')
    check(os.environ['HOST_NAME'] in board and os.environ['GUEST_NAME'] in board, 'both are on the board'); host.pump(9); guest.pump(1)


def field(player):
    """what stands on each tile of the field, as this player sees it: {tile: {object entry: guid}}"""
    seen = {t: {} for t in range(12)}
    for g, (x, y, z) in player.things.items():
        entry = g >> 24 & 0xFFFFFF
        if not 925730 <= entry <= 925737: continue
        t = min(seen, key=lambda t: math.dist((x, y), plot(t))); check(math.dist((x, y), plot(t)) < .2, 'object %d is off its tile' % entry) if math.dist((x, y), plot(t)) >= .2 else None
        check(False, 'two of %d on tile %d' % (entry, t)) if entry in seen[t] else None; seen[t][entry] = g
    return seen


def plot(t): return -800 / 3 - 26 + (t % 4 - 1.5) * 2.8, -800 / 3 - 34 + (t // 4 - 1) * 2.4


def farm(port, keys, one, two, host, guest):
    """an hour takes two seconds on the field, sunflowers always turn out golden, and the pets are well trained (qa_realm.sh, main)"""
    WEEDS, DRY, WET, WHEAT, SUN = range(925730, 925735)
    look = lambda p, t: sorted(field(p)[t])
    def work(p, t, guid=None):
        said = len(p.said); p.menu = None; x, y = plot(t); p.walk(x, y + 1.2, 1); p.send(0xB1, struct.pack('<Q', guid or next(iter(field(p)[t].values())))); p.pump(.5); return said
    def poppy(p): p.talk(KEEPER); p.pick('about my field'); return [t for _, t in p.menu[1]] if p.menu else []
    def money(): host.pump(.4); return int(sql('SELECT money FROM characters WHERE guid=%d' % one))
    def marks(): host.pump(.4); return int(sql('SELECT COALESCE(SUM(count), 0) FROM item_instance WHERE owner_guid=%d AND itemEntry BETWEEN 203608 AND 203624' % one))
    check(host.heard('Poppy has a field for you') and host.heard('4 wheat seeds'), 'told about the field, with seeds to begin with')
    host.talk(KEEPER); host.pick('invite', os.environ['GUEST_NAME']); guest.wait(lambda: guest.told('^INVITE:'), 5, 'invited')
    guest.ask('ACCEPT:' + re.match(r'INVITE:(\d+)', next(l for l in guest.lines if l.startswith('INVITE')))[1]); guest.wait(lambda: guest.map == 1700, 15, 'in the garden'); guest.pump(3)
    check(all(look(p, t) == [WEEDS] for p in (host, guest) for t in range(12)), 'both see weeds on twelve tiles, their own only')
    for t in range(8): work(host, t)
    check([look(host, t) for t in range(12)] == [[DRY]] * 8 + [[WEEDS]] * 4, 'eight tiles are tilled: %s' % field(host)); guest.pump(.5)
    check(all(look(guest, t) == [WEEDS] for t in range(12)), 'the guest sees nothing of it')
    for t in range(4): said = work(host, t); check(host.heard('You plant some wheat, %d seed' % (3 - t), said), 'wheat on tile %d' % t)
    check(look(host, 0) == [DRY, WHEAT], 'there it stands: %s' % look(host, 0)); said = work(host, 4); check(host.heard('You have no seeds', said), 'no more seeds')
    guid = field(host)[0][WHEAT]; work(guest, 0, guid); check(sql('SELECT wet FROM pet_garden_farm WHERE guid=%d AND tile=0' % one) == '0' and sql('SELECT COUNT(*) FROM pet_garden_farm WHERE guid=%d' % two) == '0', 'nobody works on the field of another')
    for t in range(3): work(host, t)
    planted = time.time(); check([look(host, t) for t in range(4)] == [[WET, WHEAT]] * 3 + [[DRY, WHEAT]], 'three are watered: %s' % [look(host, t) for t in range(4)])
    said = work(host, 0); check(host.heard('The wheat will be ripe in [1-6] hour', said), 'it takes some hours')
    was = money(); menu = poppy(host); check(len(menu) == 6 and '4 sunflower seeds for 20 silver: ripe in 24 hours' in menu and any('4 moon lily seeds for 1 gold 20 silver: ripe in 7 days' in t for t in menu), 'the seeds: %s' % menu)
    host.pick('4 sunflower seeds'); check(was - money() == 2000, 'four sunflower seeds cost 20 silver'); said = len(host.said); host.pick('That is all')
    for t in range(4, 8): work(host, t); work(host, t)
    sown = time.time(); check([look(host, t) for t in range(4, 8)] == [[WET, SUN]] * 4, 'four sunflowers, watered')
    # planting took the last of them without asking; with two kinds it asks
    host.wait(lambda: time.time() > planted + 15, 20, 'the wheat had its time'); golden = wheat = 0
    for t in range(3):
        said = work(host, t); got = host.heard('You harvest some wheat', said); check(got, 'harvested tile %d' % t); g = host.heard('made of gold', said); golden += g; wheat += got and not g
    check([look(host, t) for t in range(3)] == [[WEEDS]] * 3, 'the tiles are free again')
    check(sql('SELECT grown FROM pet_garden_farm WHERE guid=%d AND tile=3' % one) == '0' and WHEAT in look(host, 3), 'the dry one has not grown and has not died')
    # gone in the middle of it, and back
    host = relog(host, port, keys[0], one); check([look(host, t) for t in range(12)][4:] == [[WET, SUN]] * 4 + [[WEEDS]] * 4, 'the field is as it was: %s' % field(host))
    check(not host.heard('Poppy has a field for you'), 'no second present')
    host.wait(lambda: host.heard('waters your wheat|waters your sunflowers'), 170, 'a pet waters a tile')
    host.wait(lambda: time.time() > sown + 50, 60, 'the sunflowers had their time')
    for t in range(4, 8): said = work(host, t); golden += host.heard('You harvest a sunflower, and it is made of gold', said); check(host.heard('made of gold', said), 'tile %d: gold' % t)
    row = sql('SELECT crop0, golden FROM pet_garden_barn WHERE guid=%d' % one).split(); check(row == [str(wheat), str(golden)], 'in the barn: %s, counted %d %d' % (row, wheat, golden))
    # one mark a day
    was = marks(); menu = poppy(host); check(menu[0] == 'Look, a golden crop! (one Depleted Mark, you have %d)' % golden, 'the first line: %s' % menu[0]); host.pick('Look, a golden crop'); check(marks() == was + 1, 'a depleted mark')
    check(host.menu and 'come back tomorrow; you have %d' % (golden - 1) in host.menu[1][0][1], 'one a day: %s' % (host.menu and host.menu[1][:1])); host.pick('Look, a golden crop'); check(marks() == was + 1, 'no second')
    sql('UPDATE pet_garden_mark SET day = day - 1 WHERE account = 990001'); host = relog(host, port, keys[0], one); poppy(host); host.pick('Look, a golden crop'); check(marks() == was + 2, 'the next day another')
    if wheat:
        menu = host.talk(MURLOC, mine=True); check('Feed it something from your field.' in menu and len(menu) == 14, 'the pet smells it'); said = len(host.said); host.pick('from your field'); host.pick('Some wheat: Stamina 0'); check(host.heard('eats some wheat: Stamina 0 -> [12]', said), 'fed')
        if wheat > 1: was = money(); menu = poppy(host); host.pick('Sell %d wheat for %s' % (wheat - 1, ('', '4 silver 50 copper', '9 silver')[wheat - 1])); check(money() - was == 450 * (wheat - 1), 'sold'); check(not any(t.startswith('Sell') for _, t in host.menu[1]), 'the barn is empty')
    else: log('host', 'all the wheat was golden: nothing to feed or sell')
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again')


def earnings(one, host):
    """what cups, games and expeditions pay, and that the day's mark is one for all of them"""
    def money(): host.pump(.4); return int(sql('SELECT money FROM characters WHERE guid=%d' % one))
    def marks(): host.pump(.4); return int(sql('SELECT COALESCE(SUM(count), 0) FROM item_instance WHERE owner_guid=%d AND itemEntry BETWEEN 203608 AND 203624' % one))
    cup = 'The cup of rank A: '; was, had = money(), marks()
    for go in range(4):
        said = len(host.said); host.talk(CAT, mine=True); host.pick('Race'); line = next((t for _, t in host.menu[1] if t.startswith(cup)), None) if host.menu else None; check(go or line and '(25 silver and a Depleted Mark)' in line, 'the prize: %s' % line)
        host.pick('The cup of rank A'); host.wait(lambda: host.heard('wins the race cup|did not win this one|wins the .* cup of rank', said), 150, 'the cup is over')
        if host.heard('The prize money is 25 silver', said): break
        host.pump(9)
    check(money() == was + 2500 and marks() == had + 1, 'a cup of rank A: 25 silver and the mark of the day, %d and %d' % (money() - was, marks() - had)); host.pump(9)
    host.talk(CAT, mine=True); host.pick('Race'); line = next((t for _, t in host.menu[1] if t.startswith('The cup of rank')), ''); check('(30 silver)' in line, 'no second mark: %s' % line)
    was = money(); n = len(host.lines); score(host, 3, 16, 9, r'3\^16\^16\^.+ and 9 silver'); check(money() == was + 900, 'a game: 9 silver'); was = money(); send(host, MURLOC, 'The cloud isles')
    host.wait(lambda: cards(host, n), 40, 'back from the isles'); got = cards(host, n)[0]; pays = {'1': 800, '2': 1600, '3': 2400}[got['day']]; check(money() == was + pays and '%d silver' % (pays // 100) in got['brings'] and 'Mark' not in got['brings'], 'an expedition: %s' % got['brings'])
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again')


def crowd(one, two, host, guest):
    """every companion there is, of one player and then of two: all out, the whistle, the list, hide and seek, and what it costs the realm"""
    def pets(p): return [g for g in p.units if g >> 24 & 0xFFFFFF not in (KEEPER, 925711)]
    def tick(what):
        said = subprocess.run(['bash', os.path.expanduser('~/wow/tools/tanaris-setup/testrealm.sh'), 'cmd', 'tick'], capture_output=True, text=True, timeout=40).stdout
        for line in said.strip().split('\n'): log('TICK', what + ': ' + line)
    def load(what, seconds):
        bytes_ = [0, 0]; old = host.handle
        def count(op, d): bytes_[0] += 1; bytes_[1] += len(d); old(op, d)
        host.handle = count; end = time.time() + seconds
        while time.time() < end: [p.pump(0.05) for p in PLAYERS if p.map == 1700]
        host.handle = old; log('LOAD', '%s: %d packets and %.1f KB a second for one player' % (what, bytes_[0] / seconds, bytes_[1] / seconds / 1024))
    known = int(sql('SELECT COUNT(*) FROM character_spell WHERE guid=%d AND spell IN (SELECT spell FROM character_spell WHERE guid=%d)' % (one, two)))
    alone = len(pets(host)); check(alone > 190, '%d pets of one player are out (the two know %d spells in common)' % (alone, known)); load('one', 11); tick('one')
    # the whistle: all of them near, in rows
    x, y = -800 / 3 - 15, -800 / 3 + 10; host.walk(x, y, 1); host.send(0x104, struct.pack('<IIQ', 104, 0, 0)); host.pump(9)
    far = sorted(math.dist(host.where(g)[:2], (x, y)) for g in pets(host)); check(far[len(far) * 9 // 10] < 32, 'whistled for: half within %.0f yards, nine of ten within %.0f' % (far[len(far) // 2], far[len(far) * 9 // 10]))
    # one sent home, and room for it again
    host.talk(KEEPER); host.pick('choose which of my pets'); name = next(t for _, t in host.menu[1] if '(in the garden)' in t).split(' |c')[0]; host.pick(name); here = len(pets(host))
    check(here == alone - 1 and not any(t.startswith(name) and '(in the garden)' in t for _, t in host.menu[1]), '%s went home' % name); host.pick(name); check(len(pets(host)) == alone, 'and came out again')
    # nobody is left who is not here already
    said = len(host.said); play(host, 'Hide and seek'); host.wait(lambda: host.heard('They are all hiding now', said), 4, 'hide and seek with the whole collection out'); hidden = len(pets(host)) - alone; check(hidden > 3, '%d are hiding' % hidden)
    # and somebody with as many
    host.talk(KEEPER); host.pick('invite', os.environ['GUEST_NAME'].lower()); guest.wait(lambda: guest.told('^INVITE:'), 5, 'got the invitation')
    guest.ask('ACCEPT:' + re.match(r'INVITE:(\d+)', next(l for l in guest.lines if l.startswith('INVITE')))[1]); guest.wait(lambda: guest.map == 1700, 15, 'in the garden'); guest.pump(4); host.pump(1)
    both = len(pets(guest)) - hidden; check(min(2 * alone, 500) - 2 <= both <= 500, 'both together: %d, no more than 500' % both); load('two', 11); tick('two')
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again'); guest.pump(2)


def busy(host):
    """a realm that is slow, or says so: a second of it changes nothing, a while sends pets home, and they come back when it is over"""
    etc = os.path.expanduser('~/wow/servers/tc-rtstest/etc/'); before = open(etc + 'playerbots.conf').read()
    def pets(): return sum(1 for g in host.units if g >> 24 & 0xFFFFFF != KEEPER)
    def reload(): subprocess.run(['bash', os.path.expanduser('~/wow/tools/tanaris-setup/testrealm.sh'), 'cmd', 'reload config'], stdout=subprocess.DEVNULL, timeout=40)
    def slow(soft, hard):    # from how many ms on a tick is long
        text = re.sub(r'(?m)^(Playerbot.Governor.SoftUpdateTimeMs = ).*', r'\g<1>%d' % soft, before); text = re.sub(r'(?m)^(Playerbot.Governor.HardUpdateTimeMs = ).*', r'\g<1>%d' % hard, text)
        with open(etc + 'playerbots.conf', 'w') as f: f.write(text)
        reload()
    with open(etc + 'worldserver.conf', 'a') as f: f.write('\nCenturion.PetGarden.CalmSeconds = 4\n')    # qa_realm.sh back puts the old one back
    try:
        slow(110, 180); host.pump(1); all_ = pets(); check(200 < all_ <= 232, '%d pets are out' % all_)
        said = len(host.said); slow(1, 100000); host.pump(1); slow(110, 180); host.pump(5); check(pets() == all_ and not host.heard('realm is very busy', said), 'a second of it changes nothing: %d' % pets())
        slow(1, 100000); host.wait(lambda: pets() == 60, 12, 'a slow realm: sixty stay'); check(host.heard('The realm is very busy. %d of your pets went home' % (all_ - 60), said), 'and it says so')
        slow(1, 2); host.wait(lambda: pets() == 12, 12, 'a very slow one: twelve stay')
        host.talk(KEEPER); host.pick('choose which of my pets'); home = [t for _, t in host.menu[1] if 'garden)' not in t and t not in ('Next page', 'That is all.')]; host.pick(home[0]); check(pets() == 12, 'no more than that, whoever is asked')
        slow(110, 180); start = time.time(); host.wait(lambda: pets() > 60, 30, 'they come back'); log('CHECK', '%d after %d s' % (pets(), time.time() - start)); host.pump(4); check(pets() > 80, 'and go on coming: %d' % pets())
    finally:
        with open(etc + 'playerbots.conf', 'w') as f: f.write(before)
        reload()


CARRIER, BAG, ITEMS = 8485, 14156, 90000000    # the item that teaches the cat; a bag for them; their numbers on the private realm


def many_before(one):
    """a bag with five cat carriers for the host, and a cat that has learned a lot, before they log in"""
    sql('DELETE FROM character_inventory WHERE item BETWEEN %d AND %d; DELETE FROM item_instance WHERE guid BETWEEN %d AND %d' % ((ITEMS, ITEMS + 9) * 2))
    row = lambda k, entry: "(%d, %d, %d, '0 0 0 0 0 ', '%s')" % (ITEMS + k, entry, one, '0 0 0 ' * 12)
    sql('DELETE FROM character_inventory WHERE guid=%d AND bag=0 AND slot=20' % one)
    sql('INSERT INTO item_instance (guid, itemEntry, owner_guid, charges, enchantments) VALUES ' + ', '.join([row(0, BAG)] + [row(k, CARRIER) for k in range(1, 6)]))
    sql('INSERT INTO character_inventory (guid, bag, slot, item) VALUES (%d, 0, 20, %d), ' % (one, ITEMS) + ', '.join('(%d, %d, %d, %d)' % (one, ITEMS, k - 1, ITEMS + k) for k in range(1, 6)))
    sql('REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank) VALUES (%d, %d, 100, 100, 50, 0, 0, 0, 1, 0, 0, 0)' % (one, CAT))


def setting(line):
    """a setting of the private realm from now on; qa_realm.sh back puts the old file back"""
    path = os.path.expanduser('~/wow/servers/tc-rtstest/etc/worldserver.conf')
    with open(path) as f: lines = [l for l in f if not l.startswith(line.split(' ')[0])]
    with open(path, 'w') as f: f.write(''.join(lines).rstrip('\n') + '\n' + line + '\n')
    subprocess.run(['bash', os.path.expanduser('~/wow/tools/tanaris-setup/testrealm.sh'), 'cmd', 'reload config'], stdout=subprocess.DEVNULL, timeout=40)


def along_before(one):
    """five cats already, the first of them huge, and a group of them"""
    many_before(one); sql('UPDATE pet_garden_pet SET stage=2 WHERE guid=%d AND pet=%d' % (one, CAT))
    sql('REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank) VALUES ' + ', '.join('(%d, %d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)' % (one, CAT + k * 1048576) for k in range(1, 5)))
    sql("REPLACE INTO pet_garden_group (guid, number, name, pets) VALUES (%d, 1, 'Army o\\'Cats', '%s')" % (one, ','.join('%x' % (CAT + k * 1048576) for k in range(5))))


def many(port, keys, one, two, host, guest):
    """many of one kind, one that grows, and mind control of them: one, all and a group; along: what comes after that"""
    guest.sock.close(); PLAYERS.remove(guest)    # nobody else is needed, and the realm throws out who says nothing for two minutes
    def carry(k): said = len(host.said); host.send(0xAB, struct.pack('<BBBIQIB', 20, k - 1, 1, 55884, 0x4000 << 48 | ITEMS + k, 0, 0) + struct.pack('<I', 0)); host.pump(0.8); return said
    def have(k): return sql('SELECT COUNT(*) FROM item_instance WHERE guid=%d' % (ITEMS + k)) == '1'
    def cats(p=host): return [g for g in p.units if g >> 24 & 0xFFFFFF == CAT]
    def copies(): return sql('SELECT GROUP_CONCAT(pet ORDER BY pet) FROM pet_garden_pet WHERE guid=%d AND pet %% 1048576 = %d' % (one, CAT))
    def menu_of(guid):
        for _ in range(8):
            host.menu = None; host.touch(guid); host.pump(0.3)
            if host.menu and host.menu[0] == guid: return [t for _, t in host.menu[1]]
        return []
    def order(text): host.pump(0.25); host.ask(text); host.pump(0.3)
    def choose(keys_): order('PICK:1^' + ','.join(keys_))
    def listed():
        """what the window is told: {key: (spawn, creature, stage, name, kind)}, {group: (name, keys)}"""
        n = max(k for k, l in enumerate(host.lines) if l.startswith('PETS:')); pets = {}; groups = {}
        for l in host.lines[n:]:
            if l.startswith('MY:'): f = l[3:].split('^'); pets[f[0]] = int(f[1]), int(f[2]), int(f[3]), f[4], f[5]
            if l.startswith('SET:'): f = l[4:].split('^'); groups.setdefault(int(f[0]), (f[2], []))[1].extend(f[3].split(','))
        return pets, groups
    def at(guid): return host.where(guid)[:2]
    C = -800 / 3; first = '%x' % CAT
    def meet(): return {k: next(g for g in host.units if g & 0xFFFFFF == p[0] & 0xFFFFFF and g >> 24 & 0xFFFFFF == p[1]) for k, p in listed()[0].items()}
    if WHAT == 'along':
        host.talk(KEEPER); host.pick('Take me to the Pet Garden'); host.wait(lambda: host.map == 1700, 15, 'in the garden'); host.pump(3); host.ask('MINE:1'); host.wait(lambda: host.told('^LISTED'), 4, 'the list')
        guid = meet(); army = sorted(k for k, g in guid.items() if g >> 24 & 0xFFFFFF == CAT); small = next(k for k in army if k != first)
        return along(port, keys, one, host, guid, army, small, menu_of, order, choose, listed, cats)
    # outside: three more of them, a fourth is one too many
    host.pump(1); setting('Centurion.PetGarden.MaxOfKind = 4')
    for k, want in ((1, 2), (2, 3), (3, 4)):
        said = carry(k); check(host.heard('One more Bombay Cat moves into your Pet Garden. You have %d of them now' % want, said), 'carrier %d: %d cats' % (k, want)); check(not have(k), 'it is used up')
    check(copies() == ','.join(str(CAT + k * 1048576) for k in range(4)), 'their rows are there at once: %s' % copies())
    said = carry(4); check(host.heard('You have 4 of Bombay Cat. No more', said) and have(4), 'a fifth finds no room, and its carrier stays')
    check(host.talk(KEEPER) is not None, 'the keeper talks'); host.pick('Take me to the Pet Garden'); host.wait(lambda: host.map == 1700, 15, 'in the garden'); host.pump(3)
    check(len(cats()) == 4, 'four cats are out: %d' % len(cats()))
    setting('Centurion.PetGarden.MaxOfKind = 50'); carry(4); host.wait(lambda: len(cats()) == 5, 6, 'one more while its owner is in the garden: it comes at once'); check(not have(4), 'its carrier is gone')
    # the window of mind control
    n = len(host.lines); host.ask('MINE:1'); host.wait(lambda: host.told('^LISTED', n), 4, 'the list'); pets, groups = listed(); check(sum(p[1] == CAT for p in pets.values()) == 5 and len(pets) == len([g for g in host.units if g >> 24 & 0xFFFFFF != KEEPER]) and not groups, 'everybody is on it: %s' % pets)
    guid = meet(); army = sorted(k for k, p in pets.items() if p[1] == CAT); rest = [k for k in pets if k not in army]
    # growing
    menu = menu_of(guid[first]); check(len(menu) == 13 and any('It is ready to grow! It will be big.' in t for t in menu), 'it is ready: %s' % menu)
    for stage in ('big', 'huge'):
        said = len(host.said); menu_of(guid[first]); host.pick('ready to grow'); check(host.heard('is %s now, here and wherever' % stage, said), 'it is %s' % stage)
    menu = menu_of(guid[first]); check(any('It will be giant at 400: 260 now' in t for t in menu), 'and the next takes more: %s' % [t for t in menu if 'giant' in t]); host.pump(.5)
    check(sql('SELECT stage FROM pet_garden_pet WHERE guid=%d AND pet=%d' % (one, CAT)) == '2', 'it is written down')
    small = next(k for k in army if k != first); menu = menu_of(guid[small]); check(any('It will be big at 120: 0 now' in t for t in menu), 'another one of them is small'); host.pump(1.5); check(listed()[0][first][2] == 2, 'the window knows it')
    menu_of(guid[small]); n = len(host.lines); host.pick('Mind control!'); check(host.told('^CONTROL:%s$' % small, n), 'its menu opens the window with it')
    host.talk(KEEPER); host.pick('I want to lead my pets'); check(host.told('^CONTROL:0$', n), 'and the keeper does')
    # one is sent
    to = (C - 25, C + 25); was = {k: at(guid[k]) for k in army}
    choose([small]); order('SEND:%.2f^%.2f' % to); host.pump(0.5); check(small in [k for k in army if guid[k] in host.going], 'it goes'); host.pump(11)
    check(math.dist(at(guid[small]), to) < 1, 'one goes where it is sent: %.1f yards off' % math.dist(at(guid[small]), to))
    # all five
    to = (C - 8, C + 5); choose(army); order('SEND:%.2f^%.2f' % to); host.pump(0.3); ends = [host.going[guid[k]][1] + host.going[guid[k]][2] for k in army if guid[k] in host.going]; check(len(ends) == 5 and max(ends) - min(ends) < 4, 'five set off and arrive together: %.1f s apart' % (max(ends) - min(ends) if ends else -1))
    host.pump(max(0, max(ends, default=0) - time.time()) + 1); spots = [at(guid[k]) for k in army]; gaps = [math.dist(p, q) for i, p in enumerate(spots) for q in spots[:i]]
    check(max(math.dist(p, to) for p in spots) < 8 and min(gaps) > 1, 'they stand in ranks: %s, %.1f apart' % ([tuple(round(v - C, 1) for v in p) for p in spots], min(gaps)))
    host.pump(12); still = [math.dist(at(guid[k]), p) for k, p in zip(army, spots)]; check(max(still) < 0.5, 'and stay there: %.2f' % max(still))
    # places that are none
    order('SEND:0^0'); host.pump(12); check(all(math.hypot((at(guid[k])[0] - C) / 57, (at(guid[k])[1] - C) / 65) < .95 for k in army), 'nobody leaves the garden')
    for bad in ('SEND:nan^nan', 'SEND:x^y', 'SEND:', 'PICK:1^zz,,ffffffff', 'GROUP:1^', 'GROUP:0^Cats', 'GROUP:13^Cats', 'GROUP:1^%s' % ('a' * 25), 'UNGROUP:99', 'FOLLOW:0'): order(bad)
    check(sql('SELECT COUNT(*) FROM pet_garden_group WHERE guid=%d' % one) == '0', 'nonsense does nothing')
    # they follow, and the others do not
    x, y = C - 15, C + 30; host.walk(x, y, 1); host.pump(0.5); choose(army); order('FOLLOW:0'); host.pump(8); near = [math.dist(at(guid[k]), (x, y)) for k in army]; check(max(near) < 12, 'they come: %s' % [round(v) for v in near])
    for step in range(12): x, y = x - 1.2, y - 3; host.walk(x, y, 1); host.pump(0.45)
    host.pump(4); near = [math.dist(at(guid[k]), (x, y)) for k in army]; check(max(near) < 12, 'and march along: %s' % [round(v) for v in near]); behind = sum((at(guid[k])[1] - y) > 0 for k in army); check(behind == 5, 'behind their owner: %d' % behind)
    order('STAY:0'); spots = [at(guid[k]) for k in army]; host.walk(C - 20, C + 40, 1); host.pump(6); check(max(math.dist(at(guid[k]), p) for k, p in zip(army, spots)) < 1.5, 'told to stay, they stay')
    order('FREE:0'); host.pump(25); check(sum(math.dist(at(guid[k]), p) > 2 for k, p in zip(army, spots)) >= 2, 'set free, they wander')
    # groups
    n = len(host.lines); choose(army); order("GROUP:1^Army o'Cats"); choose(rest); order('GROUP:2^Others'); host.pump(2); groups = listed()[1]; check(groups == {1: ("Army o'Cats", sorted(army, key=lambda k: int(k, 16))), 2: ('Others', sorted(rest, key=lambda k: int(k, 16)))}, 'two groups: %s' % groups)
    order('UNGROUP:2'); host.pump(1.5); check(list(listed()[1]) == [1], 'one is broken up')


def along(port, keys, one, host, guid, army, small, menu_of, order, choose, listed, cats):
    C = -800 / 3; first = '%x' % CAT
    # one of them gets a name and is the one that comes along; a race takes one out of the ranks
    menu_of(guid[small]); host.pick('Give it a name', 'Shadow'); host.pump(1); g = next(g for g in cats() if host.name(g, 0x80000200 | g & 0xff) == 'Shadow'); menu = menu_of(g); check('You are the one I want with me out in the world.' in menu and len(menu) == 14, 'it could come along: %s' % menu)
    said = len(host.said); host.pick('You are the one I want'); check(host.heard('Shadow comes along now when you call a Bombay Cat outside', said), 'and will'); check('You are the one I want with me out in the world.' not in menu_of(g), 'nothing more to ask')
    host.pump(1); choose(army); order('SEND:%.2f^%.2f' % (C - 10, C + 8)); said = len(host.said); menu_of(g); host.pick('Race!'); host.pick('A friendly race: Meadow Dash'); host.wait(lambda: host.heard('The finish:', said), 90, 'one of them races in between')
    # all of it is remembered
    host = relog(host, port, keys[0], one); n = len(host.lines); check(len(cats(host)) == 5, 'five cats after logging in again: %d' % len(cats(host))); host.ask('MINE:1'); host.wait(lambda: host.told('^LISTED', n), 4, 'the list'); pets, groups = listed()
    check(groups == {1: ("Army o'Cats", sorted(army, key=lambda k: int(k, 16)))} and pets[first][2] == 2 and pets[small][3] == 'Shadow', 'the group, the big one and the name: %s %s' % (groups, pets))
    # out in the world
    host.ask('MINE:0'); host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again'); host.pump(1)
    host.units = {g: p for g, p in host.units.items() if g >> 24 & 0xFFFFFF != CAT}; host.send(0x12E, struct.pack('<BIBI', 1, 10673, 0, 0)); host.wait(lambda: 'Shadow' in named(host, CAT), 6, 'Shadow comes along: %s' % named(host, CAT))


def main():
    port, one, two = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]); keys = [l.split() for l in sys.stdin.read().strip().split('\n')]
    if WHAT == 'many': many_before(one)
    if WHAT == 'along': along_before(one)
    host = Player('host', port, *keys[0], one); PLAYERS.append(host); guest = Player('guest', port, *keys[1], two); PLAYERS.append(guest)
    home = (guest.map, *guest.pos[:2]); host.pump(2); guest.pump(1)
    if WHAT in ('farm', 'earn'): sql("REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank) VALUES (%d, 15186, 100, 100, 100, 100, 0, 0, 0, 0, 0, 0), (%d, 7385, 100, 100, 100, 100, 100, 0, 0, 0, 4, 0)" % (one, one))
    if WHAT in ('many', 'along'): return many(port, keys, one, two, host, guest)
    check(host.talk(KEEPER) is not None, 'the keeper outside talks'); host.pick('Take me to the Pet Garden')
    host.wait(lambda: host.map == 1700, 15, 'in the garden'); host.pump(3)
    if WHAT == 'logout': return logouts(port, keys, one, two, host, guest)
    if WHAT == 'day': return days(port, keys, one, host, guest)
    if WHAT == 'full': return crowd(one, two, host, guest)
    if WHAT == 'busy': return busy(host)
    if WHAT == 'farm': return farm(port, keys, one, two, host, guest)
    if WHAT == 'earn': return earnings(one, host)
    # a refusal, then the invitation
    menu = host.talk(KEEPER); check(menu and any('invite' in t for t in menu), 'the host can invite'); host.pick('invite', 'Nobodyatall')
    host.wait(lambda: host.heard('nobody called Nobodyatall'), 5, 'an unknown name is refused')
    host.talk(KEEPER); host.pick('invite', os.environ['GUEST_NAME'].lower())
    if not guest.wait(lambda: guest.told('^INVITE:'), 5, 'got the invitation'): return
    garden = re.match(r'INVITE:(\d+)\^(.+)', next(l for l in guest.lines if l.startswith('INVITE'))); check(garden[2] == os.environ['HOST_NAME'], 'it says from whom')
    guest.ask('ACCEPT:%d' % (int(garden[1]) + 1)); guest.pump(1.5); check(guest.map != 1700, 'a garden nobody asked it to stays closed')
    guest.ask('ACCEPT:' + garden[1]); guest.wait(lambda: guest.map == 1700, 15, 'in the garden')
    host.wait(lambda: host.heard('comes to visit'), 10, 'hears that somebody came'); guest.pump(4); host.pump(2)
    pets = [sum(1 for g in p.units if g >> 24 & 0xFFFFFF in (MURLOC, CAT)) for p in (host, guest)]
    check(pets == [4, 4], 'both see the four pets of both: %s' % pets)
    menu = guest.talk(KEEPER); check(menu is not None and not any('invite' in t or 'go home' in t for t in menu), 'a guest cannot invite or send away: %s' % menu)
    menu = guest.talk(MURLOC, mine=False); check(menu == ['Pet it.'], 'somebody else\'s pet can only be petted: %s' % menu)
    # an option the menu does not offer
    if guest.menu: guest.send(0x17C, struct.pack('<QII', guest.menu[0], 0, 5)); guest.pump(0.5)
    if WHAT != 'quick': contests(host, guest)
    woken = shrine(host, guest); nicknames(host, guest, woken); games(host, guest)
    said = len(host.said); guest = relog(guest, port, keys[1], two); host.wait(lambda: host.heard('comes to visit', said), 5, 'the guest is back in the same garden')
    # home again
    host.talk(KEEPER); host.pick('A visitor should go home'); host.pick(os.environ['GUEST_NAME'])
    guest.wait(lambda: guest.map != 1700, 15, 'sent home'); check((guest.map, round(guest.pos[0]), round(guest.pos[1])) == (home[0], round(home[1]), round(home[2])), 'back where it came from: %s' % (guest.pos[:2],))
    host.wait(lambda: host.heard('went home'), 5, 'hears that it left')
    guest.ask('ACCEPT:' + garden[1]); guest.pump(2); check(guest.map != 1700, 'an invitation is good for one visit')
    ornaments = expeditions(host, woken)
    host = relog(host, port, keys[0], one); stand = [g >> 24 & 0xFFFFFF for g in host.things if 925710 <= g >> 24 & 0xFFFFFF <= 925721]
    check(sorted(stand) == sorted(ornaments), 'each ornament stands there once: %s' % sorted(stand)); check(any('invite' in t for t in host.talk(KEEPER) or []), 'it is still the host')
    was = train(host) if WHAT != 'quick' else {}
    # one is away while its owner is elsewhere: they are told, and find it on their next visit
    said, far = len(host.said), len(host.lines); last = list(woken.values())[0]; send(host, last, 'The coral shore'); host.pump(0.5)
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again')
    host.wait(lambda: host.heard('is back from its expedition and waits for you', said), 12, 'told that it is back')
    # its name goes with it into the world
    host.units = {g: at for g, at in host.units.items() if g >> 24 & 0xFFFFFF != CAT}; host.send(0x12E, struct.pack('<BIBI', 1, 10673, 0, 0)); host.wait(lambda: named(host, CAT), 5, 'the cat is out in the world'); names = named(host, CAT); check(names == ["Sir Purr-O'Neil"], 'it keeps its name there: %s' % names)
    # all of it is remembered
    host.talk(KEEPER); host.pick('Take me to the Pet Garden'); host.wait(lambda: host.map == 1700, 15, 'in the garden again'); host.pump(3)
    host.wait(lambda: len(cards(host, far)) == 1, 6, 'it comes home'); host.pump(1)
    put = {g >> 24 & 0xFFFFFF for g in host.things if 925710 <= g >> 24 & 0xFFFFFF <= 925721}; check(put >= ornaments, 'the ornaments are still there: %s' % sorted(put))
    menu = play(host, 'Bounce'); check(any('Three barrels' in t and 'Your best: 2.' in t for t in menu) and any('Your best: 15.' in t for t in menu), 'the games are remembered')
    names = named(host, CAT); check(names == ["Sir Purr-O'Neil"], 'and the name: %s' % names)
    host.use(SHRINE); check(host.told('^SHRINE:0$', far) and sum(l.startswith('WOKE') for l in host.lines[far:]) == 3, 'the shrine remembers')
    for pet, mood in ((MURLOC, 'worn out'), (CAT, 'tired')) if was else ():
        menu = host.talk(pet, mine=True); check(menu and 'Train! (%s)' % mood in menu and skills(menu) == was[pet], 'still %s: %s' % (mood, menu))
    host.talk(KEEPER); host.pick('Take me back'); host.wait(lambda: host.map == 0, 15, 'outside again')


main(); print('VISIT %s' % ('FAIL: %d' % len(FAILED) if FAILED else 'ok'))
