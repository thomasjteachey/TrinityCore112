"""Stage the third talent spec's activation spell on one Spell.dbc.

Activate Tertiary Spec (63656) is Activate Secondary Spec (63644) with the
third spec as its target. The server sells the third spec only where this spell
exists (Player::IsThirdSpecAvailable), and the client casts it from
SetActiveTalentGroup(3), so every Spell.dbc needs it: each server's data/dbc,
the 3.3.5 patch-enUS-A, and the Mados patch-enUS-A / patch-enUS-B / patch-W.
Stage each file separately; a file that already has the spell is left as it is.
"""

import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC

DONOR, SPELL = 63644, 63656
NAME = 'Activate Tertiary Spec'
TEXT = 'Switch to your Tertiary Talent Specialization.'
# Spell.dbc fields: Effect_1, EffectDieSides_1, EffectBasePoints_1, name,
# description, aura description.
EFFECT, DIE_SIDES, BASE_POINTS, F_NAME, F_DESC, F_AURA = 71, 74, 80, 136, 170, 187
TALENT_SPEC_SELECT = 162


def update(dbc):
    """Add the spell. False when the file already has it."""
    donor = dbc.row(DONOR)
    if dbc.f != 234 or donor is None or dbc.s(dbc.u(donor, F_NAME)) != 'Activate Secondary Spec':
        raise ValueError(f'{dbc.path}: missing or unexpected spell {DONOR}')
    # One die side adds 1 to the base points: 1 picks the second spec.
    if (dbc.u(donor, EFFECT), dbc.u(donor, DIE_SIDES), dbc.i32(donor, BASE_POINTS)) != (TALENT_SPEC_SELECT, 1, 1):
        raise ValueError(f'{dbc.path}: unexpected effect on spell {DONOR}')

    existing = dbc.row(SPELL)
    if existing is not None:
        if dbc.s(dbc.u(existing, F_NAME)) == NAME and dbc.i32(existing, BASE_POINTS) == 2:
            return False
        raise ValueError(f'{dbc.path}: spell {SPELL} is taken by {dbc.s(dbc.u(existing, F_NAME))!r}')

    ids = dbc.ids()
    ascending = all(a < b for a, b in zip(ids, ids[1:]))
    row = dbc.append(DONOR, SPELL, ints={BASE_POINTS: 2}, strings={F_NAME: NAME, F_DESC: TEXT, F_AURA: TEXT})
    if ascending:
        # Keep the file in id order: the row goes where its id belongs.
        dbc.recs.pop()
        position = sum(1 for other in ids if other < SPELL)
        dbc.recs.insert(position, row)
    return True


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='extracted Spell.dbc')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error('stage to a separate output file')
    spells = DBC(str(args.source))
    added = update(spells)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    spells.save(str(args.output))
    print(f'{args.source}: {"added" if added else "already has"} spell {SPELL} ({spells.n} rows)')
