#!/usr/bin/env python3
"""Stage Sniper Shot DBCs from the current server or extracted client files.

Use a separate output directory. With --overlay, only files present in the
source are edited, so a test patch can continue to inherit the other DBCs.
"""

import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC


AIMED_SHOT = 19434
SNIPER_SHOT = 81542
TALENT_ID = 498
SNIPER_RANGE_ID = 200
FIRST_SKILL_LINE_ID = 25000
AIMED_RANKS = (20901, 20902, 20903, 20904)
DESCRIPTION = (
    'Aim at a location and fire a piercing shot. Each enemy in its path takes '
    'ranged weapon damage plus $s1.'
)


def spell_rows(dbc):
    for rank, aimed_id in enumerate(AIMED_RANKS):
        donor = dbc.row(aimed_id)
        if (dbc.u(donor, 71), dbc.u(donor, 74), dbc.u(donor, 209)) != (121, 1, 0x20000):
            raise ValueError(f'unexpected Aimed Shot effect or spell mask on {aimed_id}')
        bonus = (dbc.i32(donor, 80) + 1) // 2
        fields = {
            16: 64, 19: 0,  # Ground target and no unit-facing requirement.
            28: 16, 46: SNIPER_RANGE_ID, 47: 0,  # 1.5 seconds and hitscan.
            80: bonus - 1,
            86: 22, 89: 15,  # Area search around the caster for the weapon effect.
            72: 3, 87: 87,  # Dummy effect with Snowball's ground-reticle target.
            133: 538,  # Ability_Hunter_SniperShot.
        }
        if rank == 0:
            fields.update({38: 40, 39: 40})
        # Clear inherited localized Aimed Shot strings before setting enUS.
        for index in (136, 153, 170, 187):
            fields.update(dict.fromkeys(range(index, index + 16), 0))
        dbc.append(aimed_id, SNIPER_SHOT + rank, ints=fields, strings={
            136: 'Sniper Shot', 153: f'Rank {rank + 1}', 170: DESCRIPTION,
        })


def range_row(dbc):
    # Keep the ranged weapon flags and the minimum of the long hunter range.
    dbc.append(155, SNIPER_RANGE_ID, floats={3: 39.0, 4: 39.0})


def talent_row(dbc):
    aimed = next((r for r in dbc.recs if dbc.u(r, 1) == 363 and dbc.u(r, 4) == AIMED_SHOT), None)
    if aimed is None or dbc.u(aimed, 2) != 6:
        raise ValueError('Marksmanship Aimed Shot capstone is missing')
    occupied = {dbc.u(r, 3) for r in dbc.recs if dbc.u(r, 1) == 363 and dbc.u(r, 2) == 6}
    if 2 in occupied:
        raise ValueError('Marksmanship capstone column 2 is occupied')
    dbc.append(dbc.u(aimed, 0), TALENT_ID, ints={3: 2, 4: SNIPER_SHOT})


def skill_line_rows(dbc):
    donors = {dbc.u(r, 2): dbc.u(r, 0) for r in dbc.recs if dbc.u(r, 1) == 163}
    for rank, aimed_id in enumerate(AIMED_RANKS):
        next_spell = SNIPER_SHOT + rank + 1 if rank + 1 < len(AIMED_RANKS) else 0
        dbc.append(donors[aimed_id], FIRST_SKILL_LINE_ID + rank,
                   ints={2: SNIPER_SHOT + rank, 4: 4, 8: next_spell})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--overlay', action='store_true')
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error('source and output directories must differ')

    files = {
        'Spell.dbc': spell_rows,
        'SpellRange.dbc': range_row,
        'Talent.dbc': talent_row,
        'SkillLineAbility.dbc': skill_line_rows,
    }
    staged = {}
    for filename, update in files.items():
        source = args.source / filename
        if args.overlay and not source.is_file():
            continue
        dbc = DBC(str(source))
        update(dbc)
        staged[filename] = dbc
    if not staged:
        parser.error('no DBCs found')
    args.output.mkdir(parents=True, exist_ok=True)
    for filename, dbc in staged.items():
        dbc.save(str(args.output / filename))


if __name__ == '__main__':
    main()
