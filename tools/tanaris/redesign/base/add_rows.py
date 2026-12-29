"""Adds the war's buildings to a folder of 3.3.5 tables, or their solid shells to a server's vmaps. Runs on the PC and on the server.

    python3 add_rows.py dbc <folder> [<out folder>]     CreatureModelData, CreatureDisplayInfo, GameObjectDisplayInfo, Spell
    python3 add_rows.py vmaps <folder> <models folder>  GameObjectModels.dtree and War<name>Col.m2.vmo, from the .m2 files

Each row is a copy of the Goblin Workshop's in the same file with its own id, model, size and words, so a realm's tables keep their own
lineage. Rows made before are replaced, never doubled. A changed file is written beside the old one and moved over it: the test realm's
files are hard links to CenturionDev's.
"""
import json, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..', '..'), os.path.join(HERE, '..', '..', 'garrison')]
import garrison_rows
from buildings import BUILDINGS, CORE, SIEGE, model_data, display, shell_display, creature, spell, vehicle, seat, hire
INFO = os.path.join(HERE, 'models.json'); SOLDIERS = os.path.join(HERE, 'soldiers.json'); AURAS = os.path.join(HERE, 'auras.json')
f2i = lambda f: struct.unpack('<I', struct.pack('<f', f))[0]


class Table:
    def __init__(s, path):
        d = open(path, 'rb').read(); n, s.f, r, z = struct.unpack_from('<4I', d, 4); assert d[:4] == b'WDBC' and r == s.f * 4 and len(d) == 20 + n * r + z, path
        s.rows = [list(struct.unpack_from('<%dI' % s.f, d, 20 + i * r)) for i in range(n)]; s.text = bytearray(d[20 + n * r:]); s.at = {r[0]: r for r in s.rows}

    def word(s, t): o = len(s.text); s.text += t.encode() + b'\0'; return o

    def put(s, like, id, **new):
        r = list(s.at[like]); r[0] = id
        for k, v in new.items(): r[int(k[1:])] = s.word(v) if isinstance(v, str) else v
        if id in s.at: s.at[id][:] = r
        else: s.rows.append(r); s.at[id] = s.rows[-1]

    def save(s, path):
        with open(path + '.new', 'wb') as o:
            o.write(struct.pack('<4s4I', b'WDBC', len(s.rows), s.f, s.f * 4, len(s.text)) + b''.join(struct.pack('<%dI' % s.f, *r) for r in s.rows) + s.text)
        os.replace(path + '.new', path)


def box(first, b): return {'f%d' % (first + i): f2i(x) for i, x in enumerate(b[0] + b[1])}


def dbc(folder, out=None):
    info = json.load(open(INFO)); out = out or folder; os.makedirs(out, exist_ok=True)
    garrison_rows.main(folder, out)         # the workshop's seat and its three buttons; ours are copies of those
    at = lambda n: os.path.join(out if n in ('Spell', 'Vehicle', 'VehicleSeat') else folder, n + '.dbc'); T = {n: Table(at(n)) for n in ('CreatureModelData', 'CreatureDisplayInfo', 'GameObjectDisplayInfo', 'Spell', 'Vehicle', 'VehicleSeat')}; before = {n: len(t.rows) for n, t in T.items()}
    # the shell's row is missing from some of our archives: the Wall of Faith's serves as well, every field of it but name and box is empty
    go = T['GameObjectDisplayInfo']; shell = 11001 if 11001 in go.at else 11030; assert not any(go.at[shell][2:12] + go.at[shell][18:]), go.at[shell]
    T['Spell'].at[90216][46] = 14           # 60 yards, not 30: the whole building stands ahead of whoever places it, walls and gate
    for i, b in enumerate(BUILDINGS):
        for side in (0, 1):
            m = info['War' + b['key'] + 'AH'[side]]
            T['CreatureModelData'].put(4000, model_data(i, side), f2='World\\TanarisBG\\War%s%s.mdx' % (b['key'], 'AH'[side]), **box(17, m['box']))
            T['CreatureDisplayInfo'].put(40000, display(i, side), f1=model_data(i, side))
            T['Spell'].put(90216, spell(i, side), f110=creature(i, side), f133=b['icon'], f136='Build ' + b['key'], f170='Builds the %s on level ground where you point, its door toward you. %s' % (b['key'], b['about']))
        go.put(shell, shell_display(i), f1='World\\TanarisBG\\War%sCol.mdx' % b['key'], **box(12, info['War' + b['key'] + 'A']['box']))
        if 'seat' in b:
            T['VehicleSeat'].put(90000, seat(i), **{'f%d' % (3 + k): f2i(x) for k, x in enumerate(b['seat'])}); T['Vehicle'].put(1000, vehicle(i), f6=seat(i))
    for side in (0, 1):                     # the crystals at the size they stand in the match: what shows where one will go up
        like = T['CreatureDisplayInfo'].at[CORE['like'][side]]
        T['CreatureDisplayInfo'].put(CORE['like'][side], CORE['display'][side], f4=f2i(struct.unpack('<f', struct.pack('<I', like[4]))[0] * CORE['size']))
        T['Spell'].put(90216, CORE['spell'][side], f110=CORE['preview'][side], f136='Build Core', f170='Builds a Core beside a free gold mine, on level ground where you point. Your peons bring it the gold.')
    T['Spell'].put(90216, SIEGE['spell'], f110=SIEGE['entry'], f170='Builds a Goblin Workshop on level ground where you point, its gate toward you. Trains bombardiers.')
    T['VehicleSeat'].put(90000, CORE['seat'], f2=2, **{'f%d' % (3 + k): f2i(x) for k, x in enumerate(CORE['at'])}); T['Vehicle'].put(1000, CORE['vehicle'], f6=CORE['seat'])
    for k, x in enumerate(json.load(open(SOLDIERS))):
        if x['spell'] == hire(k): T['Spell'].put(95520, hire(k), f133=x['icon_id'], f136=('Train ' if x['name'] == 'Peon' else 'Hire ') + x['name'], f170='Costs %d gold. %s' % (x['cost'], x['about']))
    # Buffs, of Strength of Wrynn (73828: health, damage and healing in percent). Gone when their wearer leaves the map.
    for x in json.load(open(AURAS)):
        by = int((re.search(r'(\d+)%', x['about']) or [0, 0])[1]); every = 127; elite = x['name'] == 'Elite'; kind = 'arms' if elite or 'heals' in x['about'] else 'armour' if 'takes' in x['about'] else 'counter'
        a = {'arms': (79, 136), 'armour': (87, 0), 'counter': (4, 0)}[kind]; points = (-by if kind == 'armour' else 0 if kind == 'counter' else by) - 1
        T['Spell'].put(73828, x['spell'], f32=0x80000, f71=6, f72=6 if a[1] else 0, f73=6 if elite else 0, f80=points & 0xFFFFFFFF, f81=points & 0xFFFFFFFF if a[1] else 0, f82=99 if elite else 0, f95=a[0], f96=a[1], f97=133 if elite else 0,
                       f110=0 if kind == 'counter' else every, f111=every if a[1] else 0, f112=0, f131=0, f132=0, f133=x['icon_id'], f134=0, f136=x['name'], f170=x['about'], f187=x['about'])
    for n, t in T.items(): t.save(os.path.join(out, n + '.dbc')); print('%-22s %6d rows, now %d' % (n, before[n], len(t.rows)))


def vmaps(folder, models):
    import build_go_vmo as V
    tree = os.path.join(folder, 'GameObjectModels.dtree'); new = tree + '.new'; open(new, 'wb').write(open(tree, 'rb').read()); entries = []
    for i, b in enumerate(BUILDINGS):
        name = 'War%sCol.m2' % b['key']; vmo, lo, hi = V.build_vmo(*V.read_collision(os.path.join(models, name))); p = os.path.join(folder, name + '.vmo')
        open(p + '.new', 'wb').write(vmo); os.replace(p + '.new', p); entries.append((shell_display(i), 1, name, lo, hi))
    print('%d models listed, %d kept, %d ours' % (*V.rewrite_dtree(new, entries), len(entries))); os.replace(new, tree)


if __name__ == '__main__': {'dbc': dbc, 'vmaps': vmaps}[sys.argv[1]](*sys.argv[2:])
