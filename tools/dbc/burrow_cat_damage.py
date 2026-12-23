"""Stage the Burrow penalty and both tooltips on each Mados Spell.dbc separately."""

import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC


def update(dbc):
    burrow = dbc.row(81804)
    penalty = dbc.row(81810)
    if dbc.f != 234 or any(row is None or dbc.s(dbc.u(row, 136)) != 'Burrow'
                           for row in (burrow, penalty)):
        raise ValueError(f'{dbc.path}: missing or unexpected Burrow spells')

    # Cat Form, MOD_DAMAGE_PERCENT_DONE, one die side adds 1 to EffectBasePoints.
    if (dbc.u(penalty, 12), dbc.u(penalty, 95), dbc.u(penalty, 74)) != (1, 79, 1):
        raise ValueError(f'{dbc.path}: unexpected Cat Form penalty aura')
    if dbc.i32(penalty, 80) not in (-26, -11):
        raise ValueError(f'{dbc.path}: unexpected Cat Form penalty amount')
    struct.pack_into('<i', penalty, 80 * 4, -11)

    for row, field, old in ((burrow, 170, '25% less damage in Cat Form'),
                            (penalty, 187, 'Damage dealt reduced by 25%')):
        text = dbc.s(dbc.u(row, field))
        new = old.replace('25%', '10%')
        if old in text:
            # Another spell may share the original string.
            struct.pack_into('<I', row, field * 4, dbc.add_string(text.replace(old, new)))
        elif new not in text:
            raise ValueError(f'{dbc.path}: unexpected text for spell {dbc.u(row, 0)}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='extracted Spell.dbc')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error('stage to a separate output file')
    spells = DBC(str(args.source))
    update(spells)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    spells.save(str(args.output))
