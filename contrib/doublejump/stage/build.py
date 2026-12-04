"""Wyvern's Leap (Survival alternate capstone, 2026-12-04): append its two spells to a
Spell.dbc. Run once for the server copy and once for the patch-enUS-A copy; each clones
its templates from its own file. No SkillLineAbility rows (passive talent + hidden marker).
usage: build.py Spell.dbc outdir
"""
import struct, sys, os
sys.path.insert(0, '/home/brokilodeluxe/caps-20261204')
from dbcread import DBC

spell_in, out = sys.argv[1], sys.argv[2]
S = DBC(spell_in)
TALENT, MARKER = 81540, 81541
for sid in (TALENT, MARKER):
    assert sid not in S.byid, ('id taken', sid)

def fbits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]

def clone(tid, nid, name=None, desc=None, tip=None):
    r = list(S.byid[tid])
    r[0] = nid
    if name is not None:
        r[136] = S.add_string(name)
    if desc is not None:
        r[170] = S.add_string(desc)
    if tip is not None:
        r[187] = S.add_string(tip)
    S.recs.append(r)
    S.byid[nid] = r
    return r

def clear_effect(r, i):
    for base in (71, 74, 77, 80, 83, 86, 89, 92, 95, 98, 101, 104, 107, 110, 113, 116, 119):
        r[base + i] = 0
    for k in range(3):
        r[122 + i * 3 + k] = 0
    r[216 + i] = fbits(1.0)
    r[229 + i] = 0

DESC = ('While in the air, jump once more. The second jump takes the direction you are moving '
        'and your current movement speed.\n\n'
        'Not while mounted or swimming, or after being knocked back, until you land. '
        'It cannot carry you onto rooftops, wall tops or other places you could not reach on foot.')

# Talent rank: passive dummy on Steady Hand's frame (81302 = Asphyxiate's passive frame).
r = clone(81302, TALENT, "Wyvern's Leap", DESC, '')
for i in range(3):
    clear_effect(r, i)
r[71], r[95], r[74], r[80], r[86] = 6, 4, 1, 0xFFFFFFFF, 1   # APPLY_AURA, DUMMY, bp -1, self
r[133] = 2055                                               # Ability_Mount_Wyvern_01
r[208] = 9                                                  # hunter family
r[209] = r[210] = r[211] = 0

# Marker: the hidden, uncancellable, death-persistent, NON-passive name-marker frame (92010),
# so clients receive it (the client-tweaks DLL keys on it). Applied via spell_linked_spell.
m = clone(92010, MARKER, "Wyvern's Leap", '', '')
m[133] = 2055

os.makedirs(out, exist_ok=True)
S.write(os.path.join(out, 'Spell.dbc'))
print('ok', len(S.recs), 'talent attrs %08X marker attrs %08X' % (S.byid[TALENT][4], S.byid[MARKER][4]))
