#!/usr/bin/env python3
"""Stage Firewall from an authoritative server or extracted client DBC directory.

Use --overlay for a client patch that inherits a table from a lower patch.
The source files and all their existing rows are preserved.
"""

import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC


FIREWALL = 94478
FIREWALL_HIT = 94479
FIREWALL_SKILL_LINE_ABILITY = 25178
DESCRIPTION = (
    'Raises a 12 yd wall of flame for $d. Enemies that cross it take Fire damage '
    'and are slowed by 50% for 3 sec, once per cast.'
)


def append_row(dbc, row_id, numbers, strings):
    row = bytearray(dbc.rs)
    for index, value in {0: row_id, **numbers}.items():
        struct.pack_into('<i' if value < 0 else '<I', row, 4 * index, value)

    existing = dbc.row(row_id)
    if existing is not None:
        if all(dbc.s(dbc.u(existing, index)) == value for index, value in strings.items()):
            for index in strings:
                struct.pack_into('<I', row, 4 * index, dbc.u(existing, index))
            if row == existing:
                return
        raise ValueError(f'{dbc.path} already has a different row for {row_id}')

    for index, value in strings.items():
        struct.pack_into('<I', row, 4 * index, dbc.add_string(value))
    dbc.recs.append(row)
    dbc.n += 1


def stage_spells(dbc):
    if dbc.f != 234 or dbc.row(46836) is None:
        raise ValueError(f'{dbc.path} is missing the WotLK spell layout or Flame Patch visual')

    # Common fields: instant, level 60, any equipment, Fire icon and school.
    common = {28: 1, 35: 101, 38: 60, 39: 60, 68: -1, 133: 37, 152: 16712190, 208: 3, 225: 4}
    append_row(dbc, FIREWALL, {
        **common,
        4: 65536, 16: 64, 29: 35000, 40: 32, 42: 200, 46: 4,
        71: 3, 86: 87, 131: 33, 186: 16712190, 205: 133, 206: 1500, 214: 1,
    }, {136: 'Firewall', 170: DESCRIPTION})
    append_row(dbc, FIREWALL_HIT, {
        **common,
        5: 128, 6: 4, 40: 27, 46: 13, 71: 2, 72: 6,
        74: 84, 80: 374, 81: -50, 84: 11, 86: 6, 87: 6, 96: 33,
        131: 143, 203: 16712190, 213: 1,
        229: struct.unpack('<I', struct.pack('<f', 0.243))[0],
    }, {136: 'Firewall', 187: 'Movement speed reduced by 50%.'})


def stage_skill_line(dbc):
    if dbc.f != 14:
        raise ValueError(f'{dbc.path} does not have the WotLK SkillLineAbility layout')
    append_row(dbc, FIREWALL_SKILL_LINE_ABILITY, {1: 8, 2: FIREWALL, 4: 128, 7: 1}, {})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--overlay', action='store_true')
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error('source and output directories must differ')

    staged = {}
    for filename, update in (('Spell.dbc', stage_spells), ('SkillLineAbility.dbc', stage_skill_line)):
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
