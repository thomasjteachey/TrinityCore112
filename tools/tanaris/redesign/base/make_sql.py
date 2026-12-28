"""Writes base_world.sql and base_world_undo.sql: the buildings' creatures, their shells and their spells' script.   python make_sql.py"""
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
from buildings import BUILDINGS, display, shell_display, shell, creature, spell
info = json.load(open(os.path.join(HERE, 'models.json'))); n = len(BUILDINGS); last = lambda f: f(n - 1, 1)
undo = '''DELETE FROM creature_template WHERE entry BETWEEN {0} AND {1};
DELETE FROM creature_template_addon WHERE entry BETWEEN {0} AND {1};
DELETE FROM creature_model_info WHERE DisplayID BETWEEN {2} AND {3};
DELETE FROM gameobject_template WHERE entry BETWEEN {4} AND {5};
DELETE FROM spell_script_names WHERE spell_id BETWEEN {6} AND {7};
'''.format(creature(0, 0), last(creature), display(0, 0), last(display), shell(0), shell(n - 1), spell(0, 0), last(spell))
out = ['-- War for Tanaris, base and tech: the buildings of tools/tanaris/redesign/base/buildings.py. Written by make_sql.py; run it as often as you like.',
       '-- Each creature is a copy of the Guard Cannon (900122), each shell of the workshop\'s (900001). Health is in the server\'s own table (BUILDINGS).', undo,
       'CREATE TEMPORARY TABLE war_c SELECT * FROM creature_template WHERE entry = 900122;', 'CREATE TEMPORARY TABLE war_a SELECT * FROM creature_template_addon WHERE entry = 900122;',
       'CREATE TEMPORARY TABLE war_g SELECT * FROM gameobject_template WHERE entry = 900001;', '']
for i, b in enumerate(BUILDINGS):
    for side in (0, 1):
        r = info['War' + b['key'] + 'AH'[side]]['radius']; c = creature(i, side)
        out += ["UPDATE war_c SET entry = %d, modelid1 = %d, name = '%s', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;" % (c, display(i, side), b['key']),
                'UPDATE war_a SET entry = %d; INSERT INTO creature_template_addon SELECT * FROM war_a;' % c,
                'INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (%d, %d, %d, 2, 0);' % (display(i, side), r - 4, r + 2),
                "INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'spell_rts_workshop');" % spell(i, side)]
    out += ["UPDATE war_g SET entry = %d, displayId = %d, name = '%s (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;" % (shell(i), shell_display(i), b['key']), '']
out += ['DROP TEMPORARY TABLE war_c, war_a, war_g;', '']
open(os.path.join(HERE, 'base_world.sql'), 'w', newline='\n').write('\n'.join(out)); open(os.path.join(HERE, 'base_world_undo.sql'), 'w', newline='\n').write('-- Takes base_world.sql back.\n' + undo)
