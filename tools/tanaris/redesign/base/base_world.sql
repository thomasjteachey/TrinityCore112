-- War for Tanaris, base and tech: the buildings of tools/tanaris/redesign/base/buildings.py. Written by make_sql.py; run it as often as you like.
-- Each creature is a copy of the Guard Cannon (900122), each shell of the workshop's (900001). Health is in the server's own table (BUILDINGS).
DELETE FROM creature_template WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_template_addon WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_model_info WHERE DisplayID BETWEEN 40010 AND 40019;
DELETE FROM gameobject_template WHERE entry BETWEEN 900010 AND 900014;
DELETE FROM spell_script_names WHERE spell_id BETWEEN 95500 AND 95509;

CREATE TEMPORARY TABLE war_c SELECT * FROM creature_template WHERE entry = 900122;
CREATE TEMPORARY TABLE war_a SELECT * FROM creature_template_addon WHERE entry = 900122;
CREATE TEMPORARY TABLE war_g SELECT * FROM gameobject_template WHERE entry = 900001;

UPDATE war_c SET entry = 900130, modelid1 = 40010, name = 'Barracks', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900130; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40010, 26, 32, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95500, 'spell_rts_workshop');
UPDATE war_c SET entry = 900131, modelid1 = 40011, name = 'Barracks', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900131; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40011, 26, 32, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95501, 'spell_rts_workshop');
UPDATE war_g SET entry = 900010, displayId = 11010, name = 'Barracks (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900132, modelid1 = 40012, name = 'Lodge', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900132; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40012, 15, 21, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95502, 'spell_rts_workshop');
UPDATE war_c SET entry = 900133, modelid1 = 40013, name = 'Lodge', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900133; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40013, 15, 21, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95503, 'spell_rts_workshop');
UPDATE war_g SET entry = 900011, displayId = 11011, name = 'Lodge (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900134, modelid1 = 40014, name = 'Sanctum', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900134; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40014, 22, 28, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95504, 'spell_rts_workshop');
UPDATE war_c SET entry = 900135, modelid1 = 40015, name = 'Sanctum', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900135; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40015, 22, 28, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95505, 'spell_rts_workshop');
UPDATE war_g SET entry = 900012, displayId = 11012, name = 'Sanctum (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900136, modelid1 = 40016, name = 'Temple', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900136; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40016, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95506, 'spell_rts_workshop');
UPDATE war_c SET entry = 900137, modelid1 = 40017, name = 'Temple', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900137; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40017, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95507, 'spell_rts_workshop');
UPDATE war_g SET entry = 900013, displayId = 11013, name = 'Temple (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

UPDATE war_c SET entry = 900138, modelid1 = 40018, name = 'Forge', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900138; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40018, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95508, 'spell_rts_workshop');
UPDATE war_c SET entry = 900139, modelid1 = 40019, name = 'Forge', scale = 1, HealthModifier = 1; INSERT INTO creature_template SELECT * FROM war_c;
UPDATE war_a SET entry = 900139; INSERT INTO creature_template_addon SELECT * FROM war_a;
INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES (40019, 16, 22, 2, 0);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95509, 'spell_rts_workshop');
UPDATE war_g SET entry = 900014, displayId = 11014, name = 'Forge (BG shell)'; INSERT INTO gameobject_template SELECT * FROM war_g;

DROP TEMPORARY TABLE war_c, war_a, war_g;
