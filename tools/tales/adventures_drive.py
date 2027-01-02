#!/usr/bin/env python3
# Plays the adventures (hunt, family, machine, witness) to bot stand-ins, each ending in a run of its own, eight at once.
#   adventures_drive.py [slow] [hunt | hunt.mud | gear ...]
# Runs on the server beside the test realm of testrealm.sh (ADV_REALM: its tree, ADV_SCRIPT: that script). Speech is three times as
# fast unless "slow" is given. A run passes when every line in `must` was said, it ended by itself, and nobody kept a costume.
import sys, re, time, subprocess, os, threading, http.client, html, random
H = os.path.expanduser('~')
T = os.environ.get('ADV_REALM', H + '/wow/servers/tc-talestest_adv')
RS = os.environ.get('ADV_SCRIPT', H + '/wow/tools/adventures/testrealm.sh')
LINES = os.environ.get('ADV_LINES', os.path.dirname(RS) + '/custom_tales_adventures_lines.cpp')       # a copy: the build's sources change hands
LOG = T + '/logs/Server.log'
PORT = int(re.search(r'^SOAP\.Port\s*=\s*(\d+)', open(T + '/etc/worldserver.conf').read(), re.M)[1])
AUTH = 'Basic ' + __import__('base64').b64encode(('CLAUDEOPS:' + open(H + '/wow/bin/.claudeops_soap').read().strip()).encode()).decode()
lock = threading.Lock()
rows = []


def cmd(c):
    body = ('<?xml version="1.0" encoding="UTF-8"?><SOAP-ENV:Envelope xmlns:SOAP-ENV="http://schemas.xmlsoap.org/soap/envelope/" '
            'xmlns:ns1="urn:TC"><SOAP-ENV:Body><ns1:executeCommand><command>%s</command></ns1:executeCommand></SOAP-ENV:Body>'
            '</SOAP-ENV:Envelope>' % html.escape(c))
    with lock:
        for _ in range(3):
            try:
                con = http.client.HTTPConnection('127.0.0.1', PORT, timeout=30)
                con.request('POST', '/', body, {'Authorization': AUTH, 'Content-Type': 'application/xml; charset=utf-8'})
                got = con.getresponse().read().decode('utf-8', 'replace')
                con.close()
                return html.unescape(re.sub(r'<[^>]*>', '', got)).replace('\r', '').strip()
            except OSError as e:
                err = e
                time.sleep(0.5)
    raise err


# --- what can be said, and by which name -------------------------------------------------------------------
SAID = {}       # key: patterns, one for every part of every alternative
for m in re.finditer(r'\{\s*"((?:hunt|family|machine|witness)\.[^"]+)",\s*"((?:[^"\\]|\\.)*)"', open(LINES, encoding='utf-8').read()):
    text = m[2].replace('\\"', '"').split('\\n')
    SAID.setdefault(m[1], []).extend(re.compile('^' + re.sub(r'\\?\{(\w+)\\?\}', lambda x: '.+' if x[1] == 'where' else r"\w[\w' ]*", re.escape(p)) + '$', re.I) for p in text if p)
heard = set()

log, story, scenes, sitting, waits = [], {}, {}, {}, {}


def tail():
    f = open(LOG, errors='replace')
    f.seek(0, 2)
    buf = ''
    while True:
        c = f.read()
        if not c:
            time.sleep(0.05)
            continue
        *ls, buf = (buf + c).split('\n')
        log.extend((time.time(), l) for l in ls)


def poll():
    while True:
        try:
            a, b, c, w, every, cur = {}, {}, {}, {}, {}, {}
            for l in cmd('.tales status').split('\n'):
                if m := re.match(r'\s*(\d+) (\w+) for (\w+), (\w+(?: in)?): (.*)', l):
                    cur = dict(id=m[1], tale=m[2], phase=m[4], cast=[re.sub(r' \(.*', '', x).strip() for x in re.split(r'\), ', m[5])], raw=m[5], sit=(0, 0, False), waits='')
                    cur['far'] = min([int(x) for x in re.findall(r'\((\d+) yd', m[5])] or [9999])
                    every.setdefault(m[3], []).append(cur)
                elif m := re.match(r'\s*(\w+) waits: (.*)', l):
                    cur['waits'] = m[2]
                elif m := re.match(r'\s*scene of (\w+): sitting (\d+), (\d+) things(, closing)?', l):
                    cur['sit'] = (int(m[2]), int(m[3]), bool(m[4]))
                elif m := re.match(r'\s*story of (\w+): (\w+), stage (\d+), quest (\d+) \((\d+)\), choices (\d+), (\w+)', l):
                    a.setdefault(m[1], {})[m[2]] = dict(stage=int(m[3]), quest=int(m[4]), status=int(m[5]), choices=int(m[6]), when=m[7])
            # Three witnesses wait at the same time: whoever plays, or else the nearest.
            for P, l in every.items():
                b[P] = min(l, key=lambda s: (s['phase'] in ('gathering', 'walking in'), s['phase'] != 'fighting', s['far']))
                b[P]['all'] = {n for s in l for n in s['cast']}
                c[P], w[P] = b[P]['sit'], b[P]['waits']
            for old, new in ((story, a), (scenes, b), (sitting, c), (waits, w)):
                old.update(new)
                for k in [k for k in old if k not in new]:
                    old.pop(k, None)
        except Exception as e:
            print('poll', e)
        time.sleep(0.4)


out = open(os.path.dirname(RS) + '/adventures%s.txt' % os.environ.get('ADV_OUT', ''), 'w')
plock = threading.Lock()


def say(*x):
    with plock:
        print(*x, file=out, flush=True)
        print(*x, flush=True)


HURT = {'hunt': 9, 'machine': 9, 'family': 11, 'witness': 11}


class Run:
    def __init__(self, P, guid, what, how):
        self.Q = None
        self.P, self.guid, self.what, self.how = P, guid, what, how
        self.pos, self.keys, self.trace, self.events, self.bad, self.cast = len(log), set(), [], [], [], set()
        self.t0, self.done, self.last = time.time(), set(), {}
        self.did = lambda k: k in self.done

    def note(self, s):
        self.trace.append('%6.1f %s' % (time.time() - self.t0, s))

    def do(self, c, quiet=False):
        r = cmd('.tales ' + c).replace('\n', ' / ')
        if not quiet:
            self.note('> %s -> %s' % (c, r[:160]))
        return r

    def once(self, key, c, after=0.0):
        """After it has been possible for that long, and only the one time."""
        if key in self.done:
            return False
        first = self.last.setdefault(key, time.time())
        if time.time() - first < after:
            return False
        self.done.add(key)
        if c:
            self.do(c)
        return True

    def every(self, key, secs, c, quiet=True):
        if time.time() - self.last.get(key, 0) < secs:
            return False
        self.last[key] = time.time()
        self.do(c, quiet)
        return True

    def listen(self):
        n = len(log)
        for _, l in log[self.pos:n]:
            l = re.sub(r'^\S+ \S+ ', '', l) if re.match(r'^\d{4}-', l) else l
            m = re.match(r'^(?:\S+ )*?(\w+): (.*)$', l)
            me = self.scene and re.search(r'Tale %s\b' % self.scene['id'], l)
            if m and m[1] in self.cast:
                found = [k for k, ps in SAID.items() if any(p.match(m[2]) for p in ps)]
                self.keys.update(found)
                heard.update(found)
                self.note('%s: %s   [%s]' % (m[1], m[2][:110], ','.join(found)))
            elif me or re.search(r'\b(%s|%s|%s)\b' % (self.P, self.guid, self.Q), l) or (re.search(r'writes to ' + self.P, l)):
                if 'refus' in l.lower() and 'sets out' not in l:
                    continue
                self.events.append(l)
                self.note('- ' + l[:230])
        self.pos = n

    # --- one look at it: what would they do now? -----------------------------------------------------
    def step(self):
        self.scene = scenes.get(self.P)
        if self.scene:
            self.cast.update(self.scene['all'])
        self.listen()
        a = story.get(self.P, {}).get(self.what)
        s = self.scene
        if self.what != 'hunt' and 'struck' in self.how and self.what + '.struck.enough' in self.keys:
            self.once('enough', 'story %s abandon' % self.P, 3)
        phase = s['phase'] if s else None
        sit, things, closing = sitting.get(self.P, (0, 0, False))
        if a and a['when'] == 'over' and not s:
            return True
        if self.did('died') and self.once('on their feet', None, 9):
            self.do('wear %s health 100' % self.P) if 'dead' not in cmd('.tales look ' + self.P) else self.note('> revive -> ' + cmd('.revive ' + self.P)[:120])
        if phase == 'walking in' and self.once('slow %s' % s['id'], None, 15) or s and self.did('slow %s' % s['id']) and phase == 'walking in':
            if time.time() - self.last.get('said slow', 0) > 15:
                self.last['said slow'] = time.time()
                self.note('  waiting: %s | %s' % (waits.get(self.P), s['raw'][:150]))
        if a and not s and a['when'] == 'later':
            # The days in between.
            self.every('next', 2, 'story %s next' % self.P, False)
            return False
        if a and s and s['tale'] == self.what and not closing and phase == 'fighting':
            self.fights(s, a, sit)
            return False
        getattr(self, self.what)(a, s, phase, sit, closing)
        return False

    def fights(self, s, a, sit):
        if self.once('fight %s' % s['id'], None, 40) or self.did('fight %s' % s['id']):
            if time.time() - self.last.get('long fight', 0) > 30:       # what is keeping them?
                self.last['long fight'] = time.time()
                self.note('  long fight: %s' % s['raw'][:200])
                for who in [self.P] + s['cast']:
                    self.note('    ' + cmd('.tales look ' + who).replace('\n', ' ')[:330])
        if 'flee' in self.how and not self.did('fled') and self.once('fight seen', None, 5):
            self.done.add('fled')
            self.do('story %s go 0' % self.P)
            return
        if self.did('fled') and not self.did('back'):
            return
        if 'dies' in self.how and not self.did('died'):
            if any('is dead' in e for e in self.events):
                self.done.add('died')
            elif self.once('fight seen', None, 4) or self.did('fight seen'):
                self.every('weak', 0.8, 'wear %s health 0' % self.P)
            return
        if self.did('died') and not self.did('on their feet'):
            return
        if self.what == 'hunt' or (self.what == 'machine' and a['stage'] == 4):
            middle = not ('beside' in self.how and 'machine.beside' not in self.keys)
            self.every('middle', 4, ('step %s spot' if middle else 'story %s go 20') % self.P)
        if self.once('first blow %s' % s['id'], None, 3) or self.did('first blow %s' % s['id']):
            if time.time() - self.last.get('blow', 0) > 2:
                self.last['blow'] = time.time()
                r = self.do('strike %s %d' % (self.P, HURT[self.what]), True)
                if time.time() - self.last.get('said blow', 0) > (3 if 'strikes' not in r else 15):
                    self.last['said blow'] = time.time()
                    self.note('  blow: ' + r[:120])

    def travel(self, site, s, phase):
        """To where it happens: from a distance, so that they are set down there, and then up to it."""
        if not s:
            if self.every('travel', 20, 'story %s go %d' % (self.P, site), False):
                self.do('story %s next' % self.P, True)
        elif phase == 'walking in' and self.once('at %s %s' % (site, s['id']), None, 3):
            self.do('story %s go %d' % (self.P, 10 + site))

    def keep_standing(self):
        """A bot sits down to eat whenever it likes: up again."""
        if not re.search(r'standing 0,', cmd('.tales look ' + self.P)):
            self.do('story %s down' % self.P)

    # --- the four of them --------------------------------------------------------------------------------
    def hunt(self, a, s, phase, sit, closing):
        P, how = self.P, self.how
        if not a:
            if phase == 'asking' and s['tale'] == 'trophy' and 'hunt.ask' in self.keys:
                self.once('ask', 'answer %s %s' % (P, 'no' if 'no' in how else 'yes'), 0.5)
            return
        if not s:
            if self.did('fled'):
                self.done.add('back')
            return self.travel(0, s, phase)
        if phase == 'walking in':
            return self.travel(0, s, phase)
        if closing:
            return
        if sit == 1:
            if 'abandon' in how:
                return self.once('abandon', 'story %s abandon' % P, 6)
            if 'struck' in how:
                return self.every('hit', 3, 'strike %s 5' % P, False)
            if 'late' not in how:
                self.every('lead', 1.5, 'step %s lead' % P)
            if 'stand' in how:
                self.keep_standing()
        elif sit in (3, 4):
            if 'mud' in how:
                self.once('down', 'story %s down' % P, 0.5)
            elif 'stand' in how:
                self.keep_standing()
        elif self.did('down') and self.once('up', 'story %s down' % P):
            pass
        elif sit == 5:
            if 'party' in how and self.once('beside', None, 1):
                while rows and not self.Q:
                    q = rows.pop(0)[0]
                    if 'stands in' in cmd('.tales person ' + q):
                        self.Q = q
                self.do('beside %s %s' % (self.Q, P))
            if self.Q and self.once('beside again', None, 1.5):
                self.do('beside %s %s' % (self.Q, P))
            for i, k in enumerate((306500, 306501, 306502)):
                if self.once('click %d %s' % (k, s['id']), None, 3 + 2 * i):
                    self.do('story %s click %d' % (P, k))
        elif sit == 7:
            self.once('bait %s' % s['id'], 'step %s spot' % P, 1)
        elif sit == 10:
            if 'singed' not in how:
                self.once('run', 'story %s go 20' % P, 1)

    def family(self, a, s, phase, sit, closing):
        P, how = self.P, self.how
        if not a:
            if s and s['tale'] == 'favour' and phase == 'asking':
                if 'family.ask' in self.keys:
                    return self.once('ask', 'answer %s yes' % P, 0.5)
                return self.every('favour', 6, 'answer %s %s' % (P, 'lovely' if self.favours > 1 else 'yes'), False)
            if not s and time.time() - self.last.get('force', 0) > 6:
                self.last['force'] = time.time()
                r = self.do('force favour %s near' % P)
                if 'set out' in r:
                    self.favours, self.refused = self.favours + 1, 0
                else:
                    self.note('  ' + r.replace('\n', ' ')[:200])
                    self.refused += 1
                    if self.refused > 4 and self.favours:       # whoever began it has something on: from the top, with another
                        self.favours = self.refused = 0
                        self.do('story %s forget' % P)
            return
        st = a['stage']
        site = {1: 0, 3: 1, 5: 2}.get(st)
        if site is not None and (not s or phase == 'walking in'):
            return self.travel(site, s, phase)
        if phase != 'asking' or closing:
            return
        sid = s['id']
        if st == 1:
            if 'killed' in how:
                return self.every('kill', 3, 'strike %s 110' % P, False)
            if 'leg' in how:
                return self.once('debt', 'answer %s threat' % P, 0.5)
            if 'mute' in how:
                return
            return self.once('debt', 'answer %s %s' % (P, 'no' if 'free' in how else 'yes'), 0.5)
        if st == 2:
            no = 'never' in how or ('later' in how and not self.did('later'))
            if self.once('asks %s' % sid, 'answer %s %s' % (P, 'no' if no else 'yes'), 0.5):
                self.done.add('later')
        elif st == 3:
            if 'struck' in how:
                return self.every('hit', 3, 'strike %s 5' % P, False)       # until they have had enough of it (step)
            if sit == 1 and 'mute' not in how:
                self.once('regards', 'answer %s regards' % P, 0.5)
            elif sit == 2 and 'mute' not in how:
                self.every('offer', 2, 'answer %s %s' % (P, 'yes' if 'sold' in how else 'no'), False)       # not heard before it was asked
        elif st == 5:
            if sit == 1 and 'mute' not in how:
                if 'sits' in how and self.once('to the table', 'step %s spot' % P, 0.5):
                    return
                self.once('sits', 'story %s down' % P if 'sits' in how else 'answer %s yes' % P, 1)
            elif sit == 4 and 'mute' not in how:
                if self.did('to the table') and self.once('up again', 'story %s down' % P):
                    return
                self.every('chair', 2, 'answer %s %s' % (P, 'burn' if 'burn' in how else 'no' if 'no' in how else 'sit' if 'word' in how else 'yes'), False)

    def machine(self, a, s, phase, sit, closing):
        P, how = self.P, self.how
        if not a:
            if s and s['tale'] == 'protector' and phase == 'asking':
                if 'machine.ask' in self.keys:
                    return self.once('ask', 'answer %s yes' % P, 0.5)
                return self.every('goal', 4, 'step %s goal' % P, False)
            return
        st = a['stage']
        if st in (1, 4) and (not s or phase == 'walking in'):
            return self.travel(0, s, phase)
        if not s or closing:
            return
        if 'struck' in how:
            return self.every('hit', 1.2, 'strike %s 5' % P, False)
        if st == 1 and sit == 2:
            if 'shot' in how and 'machine.it.hello' in self.keys and 'machine.it.rises' not in self.keys:
                self.every('shot', 1.5, 'strike %s 40' % P, False)
            if 'late' not in how:
                self.every('lead', 1.5, 'step %s lead' % P)
        elif st == 1 and sit == 3:
            if 'early' in how:
                self.once('early', 'story %s click 306503' % P, 0.5)
            self.every('middle', 5, 'step %s spot' % P)
            if 'machine.it.hello' in self.keys and self.once('wait', None, 6) or self.did('wait'):
                self.every('fuse', 4, 'story %s click 306503' % P, False)
        elif st in (2, 3) and sit == 4 and phase == 'asking':
            if 'mute' in how:
                return
            self.once('seen %s' % s['id'], ('strike %s 5' if 'rude' in how else 'answer %s yes') % P, 0.5)
        elif st in (2, 3) and sit == 5:
            if self.once('chased %s' % s['id'], None, 12 if 'chased' in how else 3) or self.did('chased %s' % s['id']):
                self.every('blow', 2, 'strike %s 25' % P)
        elif st == 4 and sit == 7 and phase == 'asking' and 'mute' not in how:
            self.every('last', 2, 'answer %s %s' % (P, 'no' if 'spare' in how else 'yes'), False)

    def witness(self, a, s, phase, sit, closing):
        P, how = self.P, self.how
        if not a:
            if s and s['tale'] == 'captive':
                if phase == 'playing' or phase == 'fighting':
                    self.every('blow', 2, 'strike %s 40' % P)
                elif phase == 'asking' and 'witness.ask' in self.keys:
                    self.once('ask', 'answer %s yes' % P, 0.5)
            return
        ch = a['choices']
        guilty = ch & 3
        if 'struck' in how and s and phase != 'walking in':
            return self.every('hit', 3, 'strike %s 5' % P, False)
        if a['stage'] == 1:
            if not s or phase == 'walking in':
                left = [r for r in (1, 2, 3) if not ch & (1 << (3 + r))]
                # On foot it is half a minute from the second to the third, and that is when they come.
                if len(left) == 1 and 'right' in how and 'witness.ropes' not in self.keys and not (self.did('on foot') or self.once('on foot', None, 60)):
                    return
                if left:
                    self.travel(left[0] - 1, s, phase)
                return
            if phase == 'asking' and not closing:
                if 'scared' in how:
                    return self.once('asked %s' % s['id'], 'answer %s threat' % P, 0.5)
                if 'shy' in how:
                    return self.every('asked %s' % s['id'], 5, 'answer %s no' % P, False)
                if 'mute' not in how:
                    self.once('asked %s' % s['id'], 'answer %s %s' % (P, 'miller' if 'word' in how else 'yes'), 0.5)
            return
        if a['stage'] != 2:
            return
        if not s or phase == 'walking in':
            return self.travel(3, s, phase)
        if closing:
            return
        if 'right' in how and 'witness.which' not in self.keys or 'silent' in how and 'witness.waits' not in self.keys:
            return          # all of it is listened to
        other = [r for r in (1, 2, 3) if r != guilty][0]
        wrong = 'wrong' in how
        if sit == 3 and phase == 'asking':
            if 'unsure' in how and not self.did('unsure'):
                if self.once('first', None, 0.5):
                    self.do('answer %s 72 %d' % (P, other))
                return
            k = 'named again' if self.did('unsure') else 'named'
            if self.once(k, None, 1.5):
                who = other if wrong else guilty
                self.do('answer %s %s' % (P, {1: 'fisher', 2: 'gravedigger', 3: 'cook'}[who]) if 'word' in how else 'answer %s 72 %d' % (P, who))
        elif sit == 4 and phase == 'asking':
            if 'unsure' in how and not self.did('unsure'):
                self.done.add('unsure')
                return self.do('answer %s no' % P)
            self.once('sure', 'answer %s yes' % P, 1)
        elif sit == 6 and 'escape' not in how:
            self.every('corner', 2.5, 'strike %s 6' % P, False)

    # --- from the beginning to the end of it ------------------------------------------------------------------
    def play(self, start, must, limit):
        self.favours = self.refused = 0
        self.scene = None
        self.do('story %s forget' % self.P)
        time.sleep(1.2)             # or the last look still shows the one before
        if start:
            r = self.do('story %s %s' % (self.P, start))
            if 'stage' not in r:
                return 'NOPLACE'
            if 'Only' in r and self.what == 'witness':
                return 'NOPLACE'
            time.sleep(1.5)         # until it has been seen: nobody asks for the beginning of it again
        elif self.what != 'family':
            tale = {'hunt': 'trophy', 'machine': 'protector', 'witness': 'captive'}[self.what]
            for _ in range(6):
                if 'set out' in self.do('force %s %s near' % (tale, self.P)):
                    break
                time.sleep(5)
            else:
                return 'NOCAST'
        begun = bool(start)
        quiet = None
        while time.time() - self.t0 < limit:
            try:
                if self.step():
                    break
            except Exception as e:
                self.note('EXC %r' % e)
            if 'stand' in self.how and 'hunt.hunter.mud' in self.keys:
                return 'NOSTAND'        # it was sitting when the hunter looked, all by itself: once more, with another
            a = story.get(self.P, {}).get(self.what)
            begun |= bool(a)
            if not begun and not self.scene and self.what != 'family':
                quiet = quiet or time.time()
                if time.time() - quiet > 6:
                    if 'no' in self.how:
                        break
                    return 'NOSTART'
            else:
                quiet = None
            time.sleep(0.2)
        else:
            self.bad.append('never ended: %s %s' % (self.scene and self.scene['phase'], story.get(self.P, {}).get(self.what)))
        time.sleep(3)
        self.listen()
        for bot in sorted(self.cast):
            look = cmd('.tales look ' + bot)
            self.note('AFTER ' + look[:200])
            if 'in costume' in look and 'its part over' not in look and not any(bot in v['all'] for v in scenes.values()):
                self.bad.append(bot + ' kept the costume')
            if 'hidden' in look and not any(bot in v['all'] for v in scenes.values()):
                self.bad.append(bot + ' stays hidden')
        for e in self.events:
            # Dead, or taken up with another person: that happens. That it is free, or only hunting, must not.
            if re.search(r'who has something on: level \d+ to \d+, (free|busy, (hunting|\d+ yards|spoken))', e):
                self.bad.append(e)
        missing = [m for m in must if not (any(k in self.keys for k in m.split('|')) if re.match(r'^(hunt|family|machine|witness)\.[\w.|]+$', m) else re.search(m, '\n'.join(self.events)))]
        if missing:
            self.bad.append('missing: ' + ', '.join(missing))
        return 'FAIL ' + '; '.join(self.bad) if self.bad else 'ok'


FACE, RING, OAR, HAND, CHEESE = 'item 43483', 'item 24535', 'item (26602|25798)', 'item 25801', 'item (29455|18438)'
# adventure, how, where it begins (nothing: by itself, out of the small event), what has to be said or logged
V = [
    ('hunt', 'mud', '', 'hunt.ask hunt.yes hunt.scout.hears hunt.2.snatched hunt.mud hunt.hunter.mud hunt.mud.good hunt.1.snatched hunt.clearing hunt.bait hunt.0.snatched '
     'hunt.comes.mud hunt.log hunt.beaten hunt.same hunt.run hunt.count.6 hunt.falls hunt.end hunt.goodbye well~away'.split() + [FACE, 'writes to', 'finished the quest 306500', 'finished the quest 306501', 'finished the quest 306502']),
    ('hunt', 'stand singed', '', 'hunt.hunter.sees hunt.mud.bad hunt.comes hunt.end.singed is~flung'.split() + [FACE]),
    ('hunt', 'late', '', 'hunt.hurry hunt.ahead hunt.clearing hunt.end'.split()),
    ('hunt', 'flee', 'hunt 2', 'hunt.clearing hunt.3.chase hunt.again hunt.end'.split()),
    ('hunt', 'party', 'hunt 2', ['hunt.end', 'flung', FACE]),
    ('hunt', 'no', '', ['hunt.ask']),
    ('hunt', 'struck abandon', '', ['given up', 'hunt.yes']),
    ('hunt', 'struck', '', 'hunt.struck hunt.struck.enough hunt.end'.split()),
    ('hunt', 'dies', 'hunt 2', ['hunt.3.kills', 'is~dead', 'hunt.beaten', 'hunt.end']),
    ('family', 'dies', 'family 5', ['family.4.kills|family.5.kills|family.0.kills', 'is~dead', 'finished the quest 306506']),
    ('family', 'word', '', 'family.ask family.debt.job family.debtor.pays family.heard.paid family.regards.job family.solly.regards family.solly.loyal family.fetch family.table.6 family.table.salt '
     'family.table.under family.solly.beaten family.chair.don family.chair.take family.chair.boss'.split() + [RING, 'finished the quest 306503', 'finished the quest 306504', 'finished the quest 306505', 'finished the quest 306506', 'writes to']),
    ('family', 'free later sold sits burn', 'family 1', 'family.debtor.free family.heard.free family.regards.no family.solly.sold family.table.betrayed family.don.beaten family.chair.solly family.chair.burn.solly family.chair.free writes~to'.split() + ['with the ' + OAR]),
    ('family', 'leg burn', 'family 1', 'family.debtor.scared family.debtor.leg family.heard.leg family.solly.beaten family.chair.burn'.split() + ['with the ' + OAR]),
    ('family', 'mute', 'family 1', 'family.debtor.well family.debtor.free family.solly.well family.solly.quiet family.table.stand family.chair.cat'.split()),
    ('family', 'killed never', 'family 1', 'family.3.slain family.heard.killed family.regards.no family.regards.never'.split()),
    ('family', 'struck', 'family 3', 'family.4.struck family.struck.enough'.split()),
    ('machine', 'early chased', '', 'machine.ask machine.yes machine.it.hello machine.there machine.powder machine.notyet machine.it.boom machine.after machine.guise.out machine.it.apart machine.heat machine.forge machine.it.forge machine.it.melts machine.last machine.last.yes'.split()
     + [HAND, 'writes to', 'finished the quest 306507', 'finished the quest 306508', 'finished the quest 306509']),
    ('machine', 'shot late rude spare', 'machine 1', 'machine.powder machine.it.boom machine.it.apart machine.last.no'.split()),
    ('machine', 'late', '', 'machine.hurry machine.ahead machine.powder machine.it.boom machine.last.yes'.split()),
    ('machine', 'struck', 'machine 1', 'machine.struck machine.struck.enough'.split()),
    ('machine', 'beside mute', 'machine 4', 'machine.beside machine.it.rises machine.last.goes'.split()),
    ('machine', 'shot', '', 'machine.it.falls machine.it.rises machine.it.boom machine.last.yes'.split()),
    ('witness', 'right', '', 'witness.ask witness.story witness.ropes witness.ropes.other witness.tree witness.which witness.sure witness.beaten witness.justice witness.led.away'.split()
     + [CHEESE, 'finished the quest 306510', 'finished the quest 306511']),
    ('witness', 'wrong word scared', 'witness 1', 'witness.scared witness.whistles witness.never.said witness.bolts witness.cornered witness.beaten witness.late'.split() + [CHEESE, 'hangs for it']),
    ('witness', 'wrong escape shy', 'witness 1', 'witness.what.then witness.gone writes~to'.split()),
    ('witness', 'struck', 'witness 1', 'witness.struck witness.struck.enough'.split()),
    ('witness', 'silent', 'witness 2', 'witness.which witness.waits witness.beaten'.split()),
    ('witness', 'unsure word', 'witness 2', 'witness.not.sure witness.beaten'.split()),
]


def main():
    want = [w for w in sys.argv[1:] if w != 'slow']
    q = [v for v in V if not want or v[0] in want or any(w in want for w in (v[0] + '.' + v[1].replace(' ', '.'), v[0] + '.' + v[1].split(' ')[0]))]
    q = [(a, b, c, [m.replace('~', ' ') for m in d]) for a, b, c, d in q]
    threading.Thread(target=tail, daemon=True).start()
    threading.Thread(target=poll, daemon=True).start()
    cmd('.tales person')
    got = subprocess.run([RS, 'sql', 'characters'], input="SELECT name, guid FROM characters WHERE online=1 AND level BETWEEN 20 AND 50 AND map IN (0,1) AND zone NOT IN "
                          "(1519,1537,1637,1638,1497,1657,15,1,12,14,85,141,215) ORDER BY RAND() LIMIT 90;", capture_output=True, text=True).stdout.split('\n')[1:]
    # Whoever was given something in an earlier round does not get it a second time.
    used = set(open('used.txt').read().split()) if os.path.exists('used.txt') else set()
    rows[:] = [r for r in (r.split('\t') for r in got if r) if r[0] not in used]
    if ('talk fast' in cmd('.tales hurry')) == ('slow' in sys.argv):
        cmd('.tales hurry')
    if 'win now' not in cmd('.tales strong'):
        cmd('.tales strong')
    peace = os.environ.get('PEACE') == '1'
    if ('not at war' in cmd('.tales peaceful')) != peace:
        cmd('.tales peaceful')
    say('candidates', len(rows), 'runs', len(q), 'at peace' if peace else 'at war')
    ql = threading.Lock()
    misses = {}
    start = time.time()

    def work():
        while True:
            with ql:
                if not q or not rows:
                    return
                P, guid = rows.pop(0)
            if 'stands in' not in cmd('.tales person ' + P):
                continue
            with ql, open('used.txt', 'a') as f:
                f.write(P + '\n')
            fails = 0
            while fails < 2:
                with ql:
                    if not q:
                        return
                    v = q.pop(0)
                t = time.time()
                r = Run(P, guid, v[0], v[1].split(' '))
                try:
                    res = r.play(v[2], v[3], 1500 if 'slow' in sys.argv else 840)
                except Exception as e:
                    res = 'EXC %r' % e
                if res.startswith('NO'):
                    fails += 1
                    with ql:
                        misses[v[:2]] = misses.get(v[:2], 0) + 1
                        if misses[v[:2]] < 6:
                            q.append(v)
                say('=== %s.%s [%s, %.0f s] %s' % (v[0], v[1].replace(' ', '.'), P, time.time() - t, res))
                with plock:
                    print(*('    ' + x for x in r.trace), sep='\n', file=out, flush=True)
                cmd('.tales story %s forget' % P)
    th = [threading.Thread(target=work) for _ in range(int(os.environ.get('AT_ONCE', 8)))]
    [x.start() for x in th]
    [x.join() for x in th]
    say('left over', [v[:2] for v in q])
    say('never said:', ' '.join(sorted(k for k in SAID if k not in heard)))
    say('DONE in %.0f s' % (time.time() - start))


main()
