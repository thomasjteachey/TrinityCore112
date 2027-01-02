#!/usr/bin/env python3
"""The King's Menagerie as it is earned, on a private realm: whoever it is for gets a piece at each part of the Pet Garden, and nobody else any.

  milestones.py <world port> <characters database> <account>:<key>:<guid> <the same of a stranger>     fight.sh runs it (WHAT=milestones)

What somebody does in the garden is written into the database here, as the garden itself does it; petgarden/visit.py tests the garden."""
import os, struct, subprocess, sys, threading, time
from pathlib import Path

source = (Path(__file__).resolve().parent / 'visit.py').read_text(encoding='utf8')
exec(source[:source.index("\nREALM = int(")])
REALM, PLAYERS, DB = int(os.environ.get('REALM', '9')), [], sys.argv[2]
KEEPER, GARDEN = 925700, 1700
def sql(text): return subprocess.run(['mysql', '--defaults-file=' + os.path.expanduser('~/itemforge/my.cnf'), '-N', '-B', DB, '-e', text], capture_output=True, text=True, check=True).stdout.strip()


class Owner(Player):
    def handle(self, op, d):
        if op == 0x166: guid, _, _, _, bag, slot, item = struct.unpack_from('<QIIIBII', d); self.__dict__.setdefault('got', []).append((item, bag, slot))
        if op == 0x112: self.__dict__.setdefault('refused', []).append(d[0])
        super().handle(op, d)


def enter(label, case):
    account, key, guid = case.split(':'); p = Owner(label, int(sys.argv[1]), account, key, int(guid)); p.__dict__['got'] = []; p.pump(5)
    p.talk(KEEPER); p.pick('Take me to the Pet Garden'); p.wait(lambda: p.map == GARDEN, 10, 'in the garden'); p.pump(1); return p, int(guid)


def menu(p):
    p.talk(KEEPER); lines = [t for _, t in p.menu[1]] if p.menu else []; return lines


hers, her = enter('hers', sys.argv[3]); got = lambda item: [g for g in hers.__dict__['got'] if g[0] == item]
STEPS = [   # item, what happens, what the keeper says before
    (305927, None, None),
    (305924, 'UPDATE pet_garden_pet SET stage=1, power=90 WHERE guid={0} ORDER BY pet LIMIT 1', 'Petting Gloves: Let a pet grow big. (0 of 1)'),
    (305925, 'INSERT INTO pet_garden_farm (guid, tile, crop, grown, counted, wet) VALUES ' + ','.join('({0},%d,1,0,0,0)' % t for t in range(12)), 'Treat Belt: Have something growing on all 12 tiles of your field. (0 of 12)'),
    (305923, 'INSERT INTO pet_garden_game (guid, game, best, day, paid) VALUES ' + ','.join('({0},%d,3,0,0)' % g for g in range(6)), 'Cuffs: Score in all six of my games. (2 of 6)'),
    (305921, 'UPDATE pet_garden SET ornaments=145 WHERE guid={0}', 'Mantle: Have 3 ornaments brought home from expeditions. (0 of 3)'),
    (305926, 'UPDATE pet_garden_pet SET race_rank=3 WHERE guid={0} ORDER BY pet LIMIT 1', 'Leggings: Race one pet up to the cup of rank C, and win it. (0 of 3)'),
    (305922, 'UPDATE pet_garden_pet SET battle_rank=3 WHERE guid={0} ORDER BY pet LIMIT 1', 'Robe: Fight with one pet up to the cup of rank C, and win it. (0 of 3)'),
    (305920, 'UPDATE pet_garden_pet SET battle_rank=6 WHERE guid={0} ORDER BY pet LIMIT 1', 'Crown: Win the cup of rank S with a pet, in races or in battles. (0 of 6)'),
]
sql('INSERT INTO pet_garden_game (guid, game, best, day, paid) VALUES ({0},0,3,0,0),({0},1,3,0,0)'.format(her))    # two of the six games
hers.wait(lambda: got(305927), 20, 'gets the slippers at once: she has the pets'); hers.pump(9)
menu(hers); hers.pick("King's Menagerie"); lines = [t for _, t in hers.menu[1]] if hers.menu else []; check(len(lines) == 9 and 'Slippers: yours!' in lines, 'eight pieces in the list')
for item, change, line in STEPS[1:]:
    check(line in lines, 'the keeper says "%s"' % line) or log('hers', lines)
for item, change, line in STEPS[1:]:
    check(not got(item), '%d is not given for nothing' % item); sql(('DELETE FROM pet_garden_game WHERE guid={0}; ' * (item == 305923) + change).format(her)); hers.wait(lambda: got(item), 20, 'gets %d' % item)
hers.pump(1)
said = [t for t in hers.said if 'Poppy has something' in t]; [log('hers', t) for t in said]
check(len(said) == 8 and '(8 of 8)' in said[-1], 'told of each piece'); check(len(hers.__dict__['got']) == 8 and sql('SELECT pieces FROM kings_menagerie WHERE guid=%d' % her) == '255', 'each of them once')

# thrown away, and asked for
item, bag, slot = got(305925)[0]; log('hers', 'the belt is in bag %d, slot %d' % (bag, slot)); hers.send(0x111, struct.pack('<6B', bag, slot, 1, 0, 0, 0)); hers.pump(1)
menu(hers); hers.pick("King's Menagerie"); lines = [t for _, t in hers.menu[1]]; check('Treat Belt: lost. May I have another?' in lines and sum('yours!' in t for t in lines) == 7, 'the keeper sees what is lost')
hers.pick('Treat Belt: lost'); hers.wait(lambda: len(got(305925)) == 2, 5, 'another belt'); hers.pump(1); check('Treat Belt: yours!' in [t for _, t in hers.menu[1]], 'and has given it')
hers.pump(10); check(len(hers.__dict__['got']) == 9, 'nothing comes twice')
item, bag, slot = got(305925)[1]; hers.send(0x10A, struct.pack('<BB', bag, slot)); hers.pump(1.5); worn = lambda guid: sql('SELECT COUNT(*) FROM character_inventory i JOIN item_instance t ON t.guid=i.item WHERE i.guid=%d AND i.bag=0 AND i.slot=5 AND t.itemEntry=305925' % guid)
hers.send(0x95, struct.pack('<II', 1, 1) + b'.save\0'); hers.pump(1.5); check(worn(her) == '1', 'she can wear it')

# somebody else with all of that
other, guid = enter('other', sys.argv[4]); lines = menu(other); check(lines and not any('Menagerie' in t for t in lines), 'a stranger is not asked: %s' % lines)
other.pump(12); check(not other.__dict__['got'], 'and gets nothing')
other.send(0x95, struct.pack('<II', 1, 7) + b'.additem 305925\0'); other.wait(lambda: other.__dict__['got'], 4, 'has a belt all the same'); item, bag, slot = other.__dict__['got'][-1]
other.send(0x10A, struct.pack('<BB', bag, slot)); other.pump(1); other.send(0x95, struct.pack('<II', 1, 7) + b'.save\0'); other.pump(1.5); check(worn(guid) == '0' and other.__dict__.get('refused'), 'and cannot wear it')
print('FAILED: %d' % len(FAILED)); [print('  ', f) for f in FAILED]; sys.exit(bool(FAILED))
