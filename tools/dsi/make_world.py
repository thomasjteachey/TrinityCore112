"""The battleground's world rows for Centurion, out of a dump of Eternity's.   python make_world.py <dump.sql> <out.sql>

The dump: mysqldump --no-create-info --complete-insert --skip-extended-insert of the rows whose DELETEs are written below. What differs on
Centurion is only what its client knows under another number (rows.json, make_rows.py) and the creature guids: a guid above the table's
highest would raise the realm's next guid by millions.
"""
import re, sys
SWAP = {1284560: 92310,                                                          # the flag spell
        122880: 11990, 122921: 11991, 118240: 11992, 127538: 11993,              # objects' looks
        143514: 40270}                                                           # the piranha's
GUID = {'creature': (3300399, 899200)}                                           # first guid of the dump's run, first here
HEAD = """-- Darkspear Islands (map 2997, battleground 1157): Centurion's rows. Made by tools/dsi/make_world.py from Eternity's.
-- Client half: tools/dsi (patch-W); server tables: tools/dsi/apply_rows.py.
"""
DELETE = """DELETE FROM `battleground_template` WHERE `ID` = 1157;
DELETE FROM `gameobject_template` WHERE `entry` IN (633862,633863,637673,637674,637675,637677,641569,661004,661005);
DELETE FROM `gameobject_template_addon` WHERE `entry` IN (633862,633863,637673,637674,637675,637677,641569,661004,661005);
DELETE FROM `creature_template` WHERE `entry` IN (262383,263072);
DELETE FROM `creature_template_movement` WHERE `CreatureId` IN (262383,263072);
DELETE FROM `creature_model_info` WHERE `DisplayID` = 40270;
DELETE FROM `broadcast_text` WHERE `ID` BETWEEN 310228 AND 310252;
DELETE FROM `creature` WHERE `map` = 2997;
DELETE FROM `gameobject` WHERE `map` = 2997;
"""
# Sharks and piranhas swim and do nothing else. Without a row a creature may walk, and the server then sends it along the water's surface.
SWIMMERS = """INSERT INTO `creature_template_movement` (`CreatureId`, `Ground`, `Swim`, `Flight`, `Rooted`, `Chase`, `Random`) VALUES
(262383,0,1,0,0,0,0), (263072,0,1,0,0,0,0);
"""


def main(src, out):
    rows, used = [], set()
    for line in open(src, encoding='utf-8'):
        table = re.match(r'INSERT INTO `(\w+)`', line).group(1); head, values = line.rstrip('\n').split(' VALUES (', 1)
        if table != 'broadcast_text':
            def swap(m):
                n = int(m.group(0))
                if n in SWAP: used.add(n); return str(SWAP[n])
                return m.group(0)
            values = re.sub(r'(?<![\w.\'-])\d+(?![\w.\'])', swap, values)
        if table in GUID:
            first, here = GUID[table]; g, rest = values.split(',', 1); values = '%d,%s' % (int(g) - first + here, rest)
        rows.append('%s VALUES (%s' % (head, values))
    assert used == set(SWAP), set(SWAP) - used
    open(out, 'w', encoding='utf-8', newline='\n').write(HEAD + '\nSTART TRANSACTION;\n' + DELETE + SWIMMERS + '\n'.join(rows) + '\nCOMMIT;\n'); print(len(rows), 'rows')


main(*sys.argv[1:3])
