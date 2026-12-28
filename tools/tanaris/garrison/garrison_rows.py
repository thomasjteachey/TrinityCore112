"""What a building you sit in needs in the game's tables, the same for every realm and the client:

    python3 garrison_rows.py <folder with Spell.dbc, Vehicle.dbc, VehicleSeat.dbc> [<out folder>]

- Spell: what is on its bar, copies of the workshop's own spell (90216) in the same table. Instant, free for the game, cast by the
  building on itself; the server's spell_rts_hire does the hiring and takes the supplies.
- Vehicle 1000 and VehicleSeat 90000: a seat with CAN_CAST and without CAN_CONTROL, so whoever sits there gets the bar and can neither
  turn nor steer the building. The rider stands on top of the tower: attachment 0 of WgWorkshopBG.m2 is the model's origin, SEAT is
  where the tower's top is from there, and the server reads the same three numbers.

Tables that have the rows already get them again, never double. Written beside the old file and moved over it: a test realm's tables
are hard links to CenturionDev's.
"""
import os, struct, sys
SEAT = (0.4815, -2.2578, 32.5056)
SPELLS = [  # id, SpellIcon row, name, what the button says
    (95520, 1462, 'Hire Melee Fighter', 'Costs 60 supplies. A warrior, a rogue, or a paladin, shaman or druid who fights up close joins your army.'),
    (95521, 126, 'Hire Ranged Fighter', 'Costs 60 supplies. A hunter, a mage, a warlock, or a priest, shaman or druid who fights from range joins your army.'),
    (95522, 242, 'Hire Healer', 'Costs 60 supplies. A priest, paladin, shaman or druid who keeps the others alive joins your army. Send it with company.'),
]
# Hidden in the combat log, no target asked, instant, no duration, range self, a dummy on the caster, no visual.
ROW = {4: 256, 5: 0, 16: 0, 28: 1, 40: 0, 46: 1, 71: 3, 74: 0, 86: 1, 110: 0, 113: 0, 131: 0}


# Without flag 0x80000: it fades a vehicle, with its rider, when the camera is nearer than the model is big. This one is a building.
VEHICLE = [int(x, 16) for x in '''3e8 4000e002 0 3f860419 0 0 15f90 0 0 0 0 0 0 0 0 3f800000 3fc00000 0 38d1b717 38d1b717 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0'''.split()]
VEHICLE_SEAT = [int(x, 16) for x in '''15f90 6200000b 0 0 0 0 0 40e00000 419a51ec 0 0 3f800000 40800000 25 26 ffffffff 5b 5b 5b 0 40e00000 419a51ec 0 0 3f800000 40800000 25 26 27 0 0 0 ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff 0 0 1 0 0 0 10 0 0 0 0 0 0 0 0 0 0 0 0'''.split()]
VEHICLE_SEAT[3:6] = struct.unpack('<3I', struct.pack('<3f', *SEAT))


def read(path, fields):
    d = open(path, 'rb').read(); n, f, size, text = struct.unpack_from('<4I', d, 4); assert d[:4] == b'WDBC' and f == fields and size == 4 * f and len(d) == 20 + n * size + text, path
    return [list(struct.unpack_from('<%dI' % f, d, 20 + i * size)) for i in range(n)], bytearray(d[20 + n * size:])


def write(path, rows, words, new, before):
    ids = {r[0] for r in new}; rows = [r for r in rows if r[0] not in ids] + new; f = len(new[0]); os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    with open(path + '.new', 'wb') as o: o.write(struct.pack('<4s4I', b'WDBC', len(rows), f, 4 * f, len(words)) + b''.join(struct.pack('<%dI' % f, *r) for r in rows) + words)
    os.replace(path + '.new', path); print('%-16s %d rows, now %d' % (os.path.basename(path), before, len(rows)))


def main(folder, out=None):
    out = out or folder; at = lambda d, t: os.path.join(d, t + '.dbc')
    rows, words = read(at(folder, 'Spell'), 234); like = next(r for r in rows if r[0] == 90216); new = []
    for id, icon, name, says in SPELLS:
        r = list(like); r[0] = id; r[133] = icon
        for k, v in ROW.items(): r[k] = v
        for k, t in ((136, name), (170, says)): r[k] = len(words); words += t.encode() + b'\0'
        new.append(r)
    write(at(out, 'Spell'), rows, words, new, len(rows))
    for t, row in (('Vehicle', VEHICLE), ('VehicleSeat', VEHICLE_SEAT)): rows, words = read(at(folder, t), len(row)); write(at(out, t), rows, words, [row], len(rows))


if __name__ == '__main__': main(*sys.argv[1:3])
