"""Writes base_world.sql and base_world_undo.sql: the buildings' creatures, their shells and their spells' script.   python make_sql.py"""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
from buildings import BUILDINGS, CORE, SIEGE, PEON, MINE, display, shell_display, shell, creature, spell, vehicle, seat, hire
info = json.load(open(os.path.join(HERE, 'models.json'))); last = lambda f: f(n - 1, 1)
# the soldiers by class and who trains them, out of the server's own table; add_rows.py makes their buttons from soldiers.json
H = open(os.path.join(HERE, *[os.pardir] * 4, 'src/server/game/Battlegrounds/Zones/TanarisWarTech.h')).read(); names = re.search(r'enum Soldier : uint8\s*\{(.*?)\}', H, re.S)[1]; names = re.findall(r'SOLDIER_(\w+)', names)
rows = re.findall(r'\{ "([\w ]+)",\s*"(\w+)",\s*(?:TRT_WAR|KIND)_\w+,\s*\w+,\s*(\d+),\s*(\d+),\s*(\d+), "([^"]+)"(?:, \w+, \w+)? \}', H); assert len(rows) == len(names) == 18, (len(rows), names)
soldiers = [dict(name=r[0], icon=r[1], spell=int(r[4]), cost=int(r[2]), about=r[5]) for r in rows]
import sys, struct; sys.path.insert(0, os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art'); import chain
d = chain.Chain().read('DBFilesClient\\SpellIcon.dbc'); n, _, size, _ = struct.unpack_from('<4I', d, 4); text = d[20 + n * size:]; icons = {}
for i in range(n): a, o = struct.unpack_from('<2I', d, 20 + i * size); icons.setdefault(text[o:text.index(b'\0', o)].decode().split('\\')[-1].lower(), a)
for x in soldiers: x['icon_id'] = icons[x['icon'].lower()]
json.dump(soldiers, open(os.path.join(HERE, 'soldiers.json'), 'w'), indent=1)
# the buffs of the Forge's work and of who is strong against whom: auras.json, for add_rows.py
auras = [dict(name=a, icon=b, spell=int(c), about=d) for a, b, c, d in re.findall(r'\{ "([\w ]+)",\s*"(\w+)",\s*BUILDING_FORGE,.*?, (\d{5}), "([^"]+)" \}', H)]
auras += [dict(name=a, icon=b, spell=95566 + i, about=d) for i, (a, b, d) in enumerate((
    ('Holds the Line', 'Ability_Warrior_DefensiveStance', 'Deals 25% more damage to rogues and hunters.'), ('Hunts Casters', 'Ability_Rogue_Eviscerate', 'Deals 25% more damage to casters and healers.'),
    ('Breaks Armour', 'Spell_Fire_FlameBolt', 'Deals 25% more damage to warriors and paladins.')))]
auras += [dict(name='Elite', icon='INV_Crown_02', spell=95569, about='An elite soldier: twice the health, and deals and heals 60% more.')]
auras += [dict(name='Goblin Explosives', icon='INV_Misc_Bomb_05', spell=95570, about='Deals three times the damage to buildings and Cores.')]
assert [x['spell'] for x in auras] == list(range(95560, 95571)), auras
for x in auras: x['icon_id'] = icons[x['icon'].lower()]
json.dump(auras, open(os.path.join(HERE, 'auras.json'), 'w'), indent=1)
trains = {r.split('"')[0]: [names.index(x) for x in re.findall(r'TrainsBit\(SOLDIER_(\w+)\)', r)] for r in re.split(r'\n        \{ "', H[H.index('BUILDINGS['):H.index('enum Tech ')]) if 'RULES_TECH' in r[:80]}
bar = {i: trains[b['key']] for i, b in enumerate(BUILDINGS)}; assert all(bool(bar[i]) == ('seat' in b) for i, b in enumerate(BUILDINGS)), bar
n = len(BUILDINGS)
undo = '''DELETE FROM creature_template WHERE entry BETWEEN {0} AND {1};
DELETE FROM creature_template_addon WHERE entry BETWEEN {0} AND {1};
DELETE FROM creature_model_info WHERE DisplayID BETWEEN {2} AND {3};
DELETE FROM gameobject_template WHERE entry BETWEEN {4} AND {5};
DELETE FROM spell_script_names WHERE spell_id BETWEEN {6} AND {7} OR spell_id BETWEEN {8} AND {9};
DELETE FROM creature_template_spell WHERE CreatureID BETWEEN {0} AND {1};
DELETE FROM npc_spellclick_spells WHERE npc_entry BETWEEN {0} AND {1};
DELETE FROM vehicle_seat_addon WHERE SeatEntry BETWEEN {10} AND {11};
'''.format(creature(0, 0), last(creature), display(0, 0), last(display), shell(0), shell(n - 1), spell(0, 0), last(spell), hire(3), hire(17), seat(0), CORE['seat']) + '''DELETE FROM creature_template WHERE entry IN ({0}, {1}, {2}, {3});
DELETE FROM creature_model_info WHERE DisplayID IN ({4}, {5});
DELETE FROM gameobject_template WHERE entry = {6};
DELETE FROM spell_script_names WHERE spell_id IN ({7}, {8});
DELETE FROM creature_template_spell WHERE CreatureID IN (900120, 900121);
DELETE FROM npc_spellclick_spells WHERE npc_entry IN (900120, 900121);
DELETE FROM spell_custom_attr WHERE entry BETWEEN 95560 AND 95570;
'''.format(*PEON['entry'], *CORE['preview'], *CORE['display'], MINE['entry'], *CORE['spell'])
out = ['-- War for Tanaris, base and tech: the buildings of tools/tanaris/redesign/base/buildings.py. Written by make_sql.py; run it as often as you like.',
       '-- Each creature is a copy of the Guard Cannon (900122), each shell of the workshop\'s (900001). Health is in the server\'s own table (BUILDINGS).', undo,
       'CREATE TEMPORARY TABLE war_c SELECT * FROM creature_template WHERE entry = 900122;', 'CREATE TEMPORARY TABLE war_a SELECT * FROM creature_template_addon WHERE entry = 900122;',
       'CREATE TEMPORARY TABLE war_g SELECT * FROM gameobject_template WHERE entry = 900001;', "UPDATE war_c SET subname = '';", '']
for i, b in enumerate(BUILDINGS):
    for side in (0, 1):
        r = info['War' + b['key'] + 'AH'[side]]['radius']; c = creature(i, side); boards = 'seat' in b
        out += ["UPDATE war_c SET entry = %d, modelid1 = %d, name = '%s', scale = 1, HealthModifier = 1, VehicleId = %d, npcflag = %d; INSERT INTO creature_template SELECT * FROM war_c;" % (c, display(i, side), b['key'], vehicle(i) if boards else 0, 1 << 24 if boards else 0),
                'UPDATE war_a SET entry = %d; INSERT INTO creature_template_addon SELECT * FROM war_a;' % c,
                'INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (%d, %d, %d, 2, 0);' % (display(i, side), r - 4, r + 2),
                "INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'spell_rts_workshop');" % spell(i, side)]
        if boards:
            out += ['INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (%d, 46598, 1, 1);' % c,
                    'INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES %s;' % ', '.join('(%d, %d, %d)' % (c, k, hire(x)) for k, x in enumerate(bar[i]))]
    if 'seat' in b: out += ['INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (%d, 0, %d, 0, 1, 0, 1);' % (seat(i), info['War' + b['key'] + 'A']['front'] + 3)]
    out += ["UPDATE war_g SET entry = %d, displayId = %d, name = '%s (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;" % (shell(i), shell_display(i), b['key']), '']
out += ["INSERT INTO spell_script_names (spell_id, ScriptName) VALUES %s;" % ', '.join("(%d, 'spell_rts_hire')" % hire(x) for x in range(3, 18))]
out += ['', '-- the Goblin Workshop of the tech tree']
S = SIEGE
undo2 = ('DELETE FROM creature_template WHERE entry = {0};\nDELETE FROM creature_template_addon WHERE entry = {0};\nDELETE FROM creature_template_spell WHERE CreatureID = {0};\n'
         'DELETE FROM npc_spellclick_spells WHERE npc_entry = {0};\nDELETE FROM spell_script_names WHERE spell_id = {1};\n').format(S['entry'], S['spell'])
out += [undo2 + 'CREATE TEMPORARY TABLE war_w SELECT * FROM creature_template WHERE entry = %d;' % S['like'], 'UPDATE war_w SET entry = %d, name = \'Goblin Workshop\', subname = \'\'; INSERT INTO creature_template SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;' % S['entry'],
        'CREATE TEMPORARY TABLE war_w SELECT * FROM creature_template_addon WHERE entry = %d;' % S['like'], 'UPDATE war_w SET entry = %d; INSERT INTO creature_template_addon SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;' % S['entry'],
        'CREATE TEMPORARY TABLE war_w SELECT * FROM npc_spellclick_spells WHERE npc_entry = %d;' % S['like'], 'UPDATE war_w SET npc_entry = %d; INSERT INTO npc_spellclick_spells SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;' % S['entry'],
        'INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (%d, 0, %d);' % (S['entry'], hire(names.index('BOMBARDIER'))),
        "INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'spell_rts_workshop');" % S['spell']]
out += ['', '-- the Core one builds beside a gold mine, the peons and the mines']
for side in (0, 1):
    out += ['INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (%d, 46598, 1, 1);' % (900120 + side),
            'INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (%d, 0, %d);' % (900120 + side, hire(names.index('PEON'))),
            "INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'spell_rts_workshop');" % CORE['spell'][side],
            'INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (%d, 4, 6, 2, 0);' % CORE['display'][side],
            "UPDATE war_c SET entry = %d, modelid1 = %d, name = 'Core', scale = 1, HealthModifier = 1, VehicleId = 0, npcflag = 0; INSERT INTO creature_template SELECT * FROM war_c;" % (CORE['preview'][side], CORE['display'][side])]
for side in (0, 1):
    out += ["UPDATE war_c SET entry = %d, modelid1 = %d, name = 'Peon', type = 7, unit_flags = 0, speed_walk = 1.4, speed_run = 1.14286, BaseAttackTime = 2000, flags_extra = 66, mechanic_immune_mask = 0, AIName = 'NullCreatureAI', ScriptName = ''; INSERT INTO creature_template SELECT * FROM war_c;" % (PEON['entry'][side], PEON['look'][side])]
out += ['INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (%d, 0, %d, 0, 1, 0, 1);' % (CORE['seat'], CORE['front']),
        "UPDATE war_g SET entry = %d, displayId = %d, size = %d, name = 'Gold Mine', Data0 = 1, Data1 = 1; INSERT INTO gameobject_template SELECT * FROM war_g;" % (MINE['entry'], MINE['display'], MINE['size']), '']
out += ['-- a buff of the match is never saved with a character', 'INSERT INTO spell_custom_attr (entry, attributes) VALUES %s;' % ', '.join('(%d, 16777216)' % x['spell'] for x in auras), '']
out += ['DROP TEMPORARY TABLE war_c, war_a, war_g;', '']
open(os.path.join(HERE, 'base_world.sql'), 'w', newline='\n').write('\n'.join(out)); open(os.path.join(HERE, 'base_world_undo.sql'), 'w', newline='\n').write('-- Takes base_world.sql back.\n' + undo + undo2)
