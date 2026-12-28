-- Takes base_world.sql back.
DELETE FROM creature_template WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_template_addon WHERE entry BETWEEN 900130 AND 900139;
DELETE FROM creature_model_info WHERE DisplayID BETWEEN 40010 AND 40019;
DELETE FROM gameobject_template WHERE entry BETWEEN 900010 AND 900014;
DELETE FROM spell_script_names WHERE spell_id BETWEEN 95500 AND 95509;
