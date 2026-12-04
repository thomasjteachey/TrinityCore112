import re, html, subprocess
C = '--defaults-file=/home/brokilodeluxe/itemforge/my.cnf'
x = subprocess.run(['mysql', C, '--xml', '--raw', '-e',
    "SELECT ROUTINE_DEFINITION AS d FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA='helper' AND ROUTINE_NAME='spMakeLPlusTalents'"],
    capture_output=True, text=True, check=True).stdout
body = html.unescape(re.search(r'<field name="d">(.*?)</field>', x, re.S).group(1))
open('proc_body.sql', 'w').write(body)
assert ' 81540, ' not in body, 'already added'
assert 'SELECT 2113,' not in body, 'scratch id 2113 taken'
assert 'order by tabId, TierId, ColumnIndex, ID;' in body, 'ID sort missing'
COLS = ("`ID`, `TabID`, `TierID`, `ColumnIndex`, `SpellRank_1`, `SpellRank_2`, `SpellRank_3`, `SpellRank_4`, "
        "`SpellRank_5`, `SpellRank_6`, `SpellRank_7`, `SpellRank_8`, `SpellRank_9`, `PrereqTalent_1`, "
        "`PrereqTalent_2`, `PrereqTalent_3`, `PrereqRank_1`, `PrereqRank_2`, `PrereqRank_3`, `Flags`, "
        "`RequiredSpellID`, `CategoryMask_1`, `CategoryMask_2`")
block = ["    -- Survival: Wyvern's Leap (alternate to Wyvern Sting), 2026-12-04",
         '    INSERT INTO dbc.talent_temp (%s)' % COLS,
         '    SELECT 2113, `TabID`, `TierID`, `ColumnIndex`, 81540, 0, 0, 0, 0, 0, 0, 0, 0, `PrereqTalent_1`, 0, 0, '
         '`PrereqRank_1`, 0, 0, `Flags`, 0, 0, 0',
         '    FROM dbc.talent_temp WHERE `SpellRank_1` = 19386 AND `TierID` = 6;', '']
marker = '    ###END STEPS####'
assert body.count(marker) == 1
body = body.replace(marker, '\n'.join(block) + '\n' + marker)
open('proc_new.sql', 'w').write('DROP PROCEDURE IF EXISTS helper.spMakeLPlusTalents;\nDELIMITER $$\n'
    'CREATE DEFINER=`brokilodeluxe`@`%` PROCEDURE helper.spMakeLPlusTalents()\n' + body + '$$\nDELIMITER ;\n')
print('proc ok', len(body))
