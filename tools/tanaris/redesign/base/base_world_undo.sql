-- Takes base_world.sql back.
DELETE FROM creature_template WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_template_addon WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_model_info WHERE DisplayID BETWEEN 40010 AND 40019;
DELETE FROM gameobject_template WHERE entry BETWEEN 900010 AND 900014;
DELETE FROM spell_script_names WHERE spell_id BETWEEN 95500 AND 95509 OR spell_id BETWEEN 95533 AND 95546;
DELETE FROM creature_template_spell WHERE CreatureID BETWEEN 900130 AND 900139;
DELETE FROM npc_spellclick_spells WHERE npc_entry BETWEEN 900130 AND 900139;
DELETE FROM vehicle_seat_addon WHERE SeatEntry BETWEEN 90010 AND 90014;
DELETE FROM creature_template WHERE entry IN (900160, 900161, 900162, 900163);
DELETE FROM creature_model_info WHERE DisplayID IN (40020, 40021);
DELETE FROM gameobject_template WHERE entry = 900040;
DELETE FROM spell_script_names WHERE spell_id IN (95510, 95511);
DELETE FROM creature_template_spell WHERE CreatureID IN (900120, 900121);
DELETE FROM npc_spellclick_spells WHERE npc_entry IN (900120, 900121);
DELETE FROM spell_custom_attr WHERE entry BETWEEN 95550 AND 95559;
