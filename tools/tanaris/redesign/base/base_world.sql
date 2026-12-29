-- War for Tanaris, base and tech: the buildings of tools/tanaris/redesign/base/buildings.py. Written by make_sql.py; run it as often as you like.
-- Each creature is a copy of the Guard Cannon (900122), each shell of the workshop's (900001). Health is in the server's own table (BUILDINGS).
DELETE FROM creature_template WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_template_addon WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_model_info WHERE DisplayID BETWEEN 40010 AND 40019;
DELETE FROM gameobject_template WHERE entry BETWEEN 900010 AND 900014;
DELETE FROM spell_script_names WHERE spell_id BETWEEN 95500 AND 95509 OR spell_id BETWEEN 95533 AND 95547;
DELETE FROM creature_template_spell WHERE CreatureID BETWEEN 900130 AND 900139;
DELETE FROM npc_spellclick_spells WHERE npc_entry BETWEEN 900130 AND 900139;
DELETE FROM vehicle_seat_addon WHERE SeatEntry BETWEEN 90010 AND 90014;
DELETE FROM creature_template WHERE entry IN (900160, 900161, 900162, 900163);
DELETE FROM creature_model_info WHERE DisplayID IN (40020, 40021);
DELETE FROM gameobject_template WHERE entry = 900040;
DELETE FROM spell_script_names WHERE spell_id IN (95510, 95511);
DELETE FROM creature_template_spell WHERE CreatureID IN (900120, 900121);
DELETE FROM npc_spellclick_spells WHERE npc_entry IN (900120, 900121);
DELETE FROM spell_custom_attr WHERE entry BETWEEN 95560 AND 95570;

CREATE TEMPORARY TABLE war_c SELECT * FROM creature_template WHERE entry = 900122;
CREATE TEMPORARY TABLE war_a SELECT * FROM creature_template_addon WHERE entry = 900122;
CREATE TEMPORARY TABLE war_g SELECT * FROM gameobject_template WHERE entry = 900001;
UPDATE war_c SET subname = '';

UPDATE war_c SET entry = 900130, modelid1 = 40010, name = 'Barracks', scale = 1, HealthModifier = 1, VehicleId = 1010, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900130; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40010, 26, 32, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95500, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900130, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900130, 0, 95533), (900130, 1, 95534), (900130, 2, 95543);
UPDATE war_c SET entry = 900131, modelid1 = 40011, name = 'Barracks', scale = 1, HealthModifier = 1, VehicleId = 1010, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900131; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40011, 26, 32, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95501, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900131, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900131, 0, 95533), (900131, 1, 95534), (900131, 2, 95543);
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90010, 0, 26, 0, 1, 0, 1);
UPDATE war_g SET entry = 900010, displayId = 11010, name = 'Barracks (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900132, modelid1 = 40012, name = 'Lodge', scale = 1, HealthModifier = 1, VehicleId = 1011, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900132; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40012, 15, 21, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95502, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900132, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900132, 0, 95535), (900132, 1, 95536), (900132, 2, 95544);
UPDATE war_c SET entry = 900133, modelid1 = 40013, name = 'Lodge', scale = 1, HealthModifier = 1, VehicleId = 1011, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900133; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40013, 15, 21, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95503, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900133, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900133, 0, 95535), (900133, 1, 95536), (900133, 2, 95544);
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90011, 0, 18, 0, 1, 0, 1);
UPDATE war_g SET entry = 900011, displayId = 11011, name = 'Lodge (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900134, modelid1 = 40014, name = 'Sanctum', scale = 1, HealthModifier = 1, VehicleId = 1012, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900134; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40014, 22, 28, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95504, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900134, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900134, 0, 95537), (900134, 1, 95538), (900134, 2, 95545);
UPDATE war_c SET entry = 900135, modelid1 = 40015, name = 'Sanctum', scale = 1, HealthModifier = 1, VehicleId = 1012, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900135; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40015, 22, 28, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95505, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900135, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900135, 0, 95537), (900135, 1, 95538), (900135, 2, 95545);
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90012, 0, 29, 0, 1, 0, 1);
UPDATE war_g SET entry = 900012, displayId = 11012, name = 'Sanctum (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900136, modelid1 = 40016, name = 'Temple', scale = 1, HealthModifier = 1, VehicleId = 1013, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900136; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40016, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95506, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900136, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900136, 0, 95539), (900136, 1, 95540), (900136, 2, 95541), (900136, 3, 95546);
UPDATE war_c SET entry = 900137, modelid1 = 40017, name = 'Temple', scale = 1, HealthModifier = 1, VehicleId = 1013, npcflag = 16777216; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900137; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40017, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95507, 'spell_rts_workshop');
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900137, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900137, 0, 95539), (900137, 1, 95540), (900137, 2, 95541), (900137, 3, 95546);
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90013, 0, 21, 0, 1, 0, 1);
UPDATE war_g SET entry = 900013, displayId = 11013, name = 'Temple (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900138, modelid1 = 40018, name = 'Forge', scale = 1, HealthModifier = 1, VehicleId = 0, npcflag = 0; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900138; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40018, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95508, 'spell_rts_workshop');
UPDATE war_c SET entry = 900139, modelid1 = 40019, name = 'Forge', scale = 1, HealthModifier = 1, VehicleId = 0, npcflag = 0; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900139; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40019, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95509, 'spell_rts_workshop');
UPDATE war_g SET entry = 900014, displayId = 11014, name = 'Forge (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95533, 'spell_rts_hire'), (95534, 'spell_rts_hire'), (95535, 'spell_rts_hire'), (95536, 'spell_rts_hire'), (95537, 'spell_rts_hire'), (95538, 'spell_rts_hire'), (95539, 'spell_rts_hire'), (95540, 'spell_rts_hire'), (95541, 'spell_rts_hire'), (95542, 'spell_rts_hire'), (95543, 'spell_rts_hire'), (95544, 'spell_rts_hire'), (95545, 'spell_rts_hire'), (95546, 'spell_rts_hire'), (95547, 'spell_rts_hire');

-- the Goblin Workshop of the tech tree
DELETE FROM creature_template WHERE entry = 900164;
DELETE FROM creature_template_addon WHERE entry = 900164;
DELETE FROM creature_template_spell WHERE CreatureID = 900164;
DELETE FROM npc_spellclick_spells WHERE npc_entry = 900164;
DELETE FROM spell_script_names WHERE spell_id = 95512;
CREATE TEMPORARY TABLE war_w SELECT * FROM creature_template WHERE entry = 900116;
UPDATE war_w SET entry = 900164, name = 'Goblin Workshop', subname = ''; INSERT INTO creature_template SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;
CREATE TEMPORARY TABLE war_w SELECT * FROM creature_template_addon WHERE entry = 900116;
UPDATE war_w SET entry = 900164; INSERT INTO creature_template_addon SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;
CREATE TEMPORARY TABLE war_w SELECT * FROM npc_spellclick_spells WHERE npc_entry = 900116;
UPDATE war_w SET npc_entry = 900164; INSERT INTO npc_spellclick_spells SELECT * FROM war_w; DROP TEMPORARY TABLE war_w;
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900164, 0, 95547);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95512, 'spell_rts_workshop');

-- the Core one builds beside a gold mine, the peons and the mines
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900120, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900120, 0, 95542);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95510, 'spell_rts_workshop');
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40020, 4, 6, 2, 0);
UPDATE war_c SET entry = 900162, modelid1 = 40020, name = 'Core', scale = 1, HealthModifier = 1, VehicleId = 0, npcflag = 0; INSERT INTO creature_template SELECT * FROM war_c;
INSERT INTO npc_spellclick_spells (npc_entry, spell_id, cast_flags, user_type) VALUES (900121, 46598, 1, 1);
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900121, 0, 95542);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95511, 'spell_rts_workshop');
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40021, 4, 6, 2, 0);
UPDATE war_c SET entry = 900163, modelid1 = 40021, name = 'Core', scale = 1, HealthModifier = 1, VehicleId = 0, npcflag = 0; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_c SET entry = 900160, modelid1 = 585, name = 'Peon', type = 7, unit_flags = 0, speed_walk = 1.4, speed_run = 1.14286, BaseAttackTime = 2000, flags_extra = 66, mechanic_immune_mask = 0, AIName = 'NullCreatureAI', ScriptName = ''; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_c SET entry = 900161, modelid1 = 10038, name = 'Peon', type = 7, unit_flags = 0, speed_walk = 1.4, speed_run = 1.14286, BaseAttackTime = 2000, flags_extra = 66, mechanic_immune_mask = 0, AIName = 'NullCreatureAI', ScriptName = ''; INSERT INTO creature_template SELECT * FROM war_c;
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90014, 0, 16, 0, 1, 0, 1);
UPDATE war_g SET entry = 900040, displayId = 647, size = 3, name = 'Gold Mine', Data0 = 1, Data1 = 1; INSERT INTO gameobject_template SELECT * FROM war_g;

-- a buff of the match is never saved with a character
INSERT INTO spell_custom_attr (entry, attributes) VALUES (95560, 16777216), (95561, 16777216), (95562, 16777216), (95563, 16777216), (95564, 16777216), (95565, 16777216), (95566, 16777216), (95567, 16777216), (95568, 16777216), (95569, 16777216), (95570, 16777216);

DROP TEMPORARY TABLE war_c, war_a, war_g;
