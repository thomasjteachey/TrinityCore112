#!/usr/bin/env python3
"""Adds Crop Dusted (94480), what the /fart cloud leaves on other players, to a Spell.dbc. custom_fart_cloud.cpp applies it.

  crop_dusted.py <Spell.dbc> <new file>     every other row stays as it is; nothing to do if the row is there already

The client needs the row in BOTH patch-W and patch-enUS-A (patch-W's Spell.dbc is read first), the realm in its own Spell.dbc.
"""
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
sys.path.insert(1, str(Path(__file__).resolve().parents[1] / 'dbc'))
from dbcrow import DBC                                          # noqa: E402
from violet_hold_firewall import append_row                     # noqa: E402

CROP_DUSTED = 94480
TEXT = "Walked through somebody's fart. Spirit reduced by 1."
ONE = struct.unpack('<I', struct.pack('<f', 1.0))[0]
ROW = {
    # no dispel type (2), no mechanic (3) and no school (225): not magic, curse, disease, poison or physical, so nothing takes it off
    4: 0x24000000,                                              # a debuff, and immunities neither stop nor remove it
    6: 0x4,                                                     # needs no line of sight
    28: 1, 35: 101, 40: 5, 46: 1, 68: -1,                       # instant, always, 300 s, on oneself, no weapon needed
    71: 6, 74: 1, 80: -2, 86: 1, 95: 29, 110: 4,                # aura: stat, Spirit, -2 + 1
    133: 97,                                                    # Spell_Shadow_PlagueCloud
    152: 16712190, 169: 16712190, 186: 16712190, 203: 16712190, 216: ONE, 217: ONE, 218: ONE,
}


def main():
    source, target = Path(sys.argv[1]), Path(sys.argv[2])
    if source.resolve() == target.resolve():
        sys.exit('the new file has to be another one')
    dbc = DBC(str(source))
    if dbc.f != 234:
        sys.exit(f'{source}: not the WotLK spell layout')
    append_row(dbc, CROP_DUSTED, ROW, {136: 'Crop Dusted', 170: TEXT, 187: TEXT})
    target.parent.mkdir(parents=True, exist_ok=True)
    dbc.save(str(target))


if __name__ == '__main__':
    main()
