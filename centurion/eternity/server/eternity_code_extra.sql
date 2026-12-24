-- Eternity: rows that go with the spell scripts (spell_eternity_<class>.cpp) and are not bindings of them.
-- build_sql.py appends this file to eternity_world_code.sql; apply it WITH the server build that has the scripts.
-- Stock scripts the Eternity scripts take the place of (with both bound, both would act).
DELETE FROM spell_script_names WHERE spell_id = -12834 AND ScriptName = 'spell_warr_deep_wounds_aura';
DELETE FROM spell_script_names WHERE spell_id = -1311606 AND ScriptName = 'spell_pal_holy_shock';
DELETE FROM spell_script_names WHERE spell_id = 20210 AND ScriptName = 'spell_pal_illumination';
DELETE FROM spell_script_names WHERE spell_id = 20185 AND ScriptName = 'spell_pal_judgement_of_light_heal';
DELETE FROM spell_script_names WHERE spell_id = 20186 AND ScriptName = 'spell_pal_judgement_of_wisdom_mana';
DELETE FROM spell_script_names WHERE spell_id = 412018 AND ScriptName = 'spell_pal_sacred_shield';
DELETE FROM spell_script_names WHERE ABS(spell_id) IN (20271, 1310994) AND ScriptName = 'spell_pal_judgement';
DELETE FROM spell_script_names WHERE spell_id = -1454 AND ScriptName = 'spell_warl_life_tap';
DELETE FROM spell_script_names WHERE spell_id = -18094 AND ScriptName = 'spell_warl_glyph_of_corruption_nightfall';
DELETE FROM spell_script_names WHERE spell_id = 408255 AND ScriptName = 'spell_dru_eclipse';
DELETE FROM spell_script_names WHERE spell_id = 22842 AND ScriptName = 'spell_dru_frenzied_regeneration';
DELETE FROM spell_script_names WHERE spell_id = 29166 AND ScriptName = 'spell_dru_innervate';
-- Lay on Hands: Forever's has no Forbearance rule (tooltip and data); the 3.3.5 script refuses it under Forbearance.
DELETE FROM spell_script_names WHERE spell_id = -633 AND ScriptName = 'spell_pal_lay_on_hands';
-- Stock scripts that cannot attach to Forever's rows (each only fills the log with an error at start).
DELETE FROM spell_script_names WHERE spell_id = -17 AND ScriptName = 'spell_pri_power_word_shield';
DELETE FROM spell_script_names WHERE ABS(spell_id) IN (402174, 1240720, 1240721, 1316995) AND ScriptName = 'spell_pri_penance';
DELETE FROM spell_script_names WHERE ABS(spell_id) IN (408341, 408342, 408343, 408344, 408345) AND ScriptName = 'spell_sha_fire_nova';
DELETE FROM spell_script_names WHERE ABS(spell_id) IN (408120, 1238214, 1238215) AND ScriptName = 'spell_dru_wild_growth';
DELETE FROM spell_script_names WHERE spell_id = 16191 AND ScriptName = 'spell_sha_mana_tide';
-- Seal of Righteousness: the core's own script, on Forever's seven ranks.
INSERT IGNORE INTO spell_script_names (spell_id, ScriptName) VALUES (20287,'spell_pal_seal_of_righteousness'),(20288,'spell_pal_seal_of_righteousness'),(20289,'spell_pal_seal_of_righteousness'),(20290,'spell_pal_seal_of_righteousness'),(20291,'spell_pal_seal_of_righteousness'),(20292,'spell_pal_seal_of_righteousness'),(20293,'spell_pal_seal_of_righteousness');
-- Master Demonologist: spell_ety_warl_demon_talent_sync has the demon cast its aura with the talent's value; the
-- 3.3.5 pet-aura rows would add the old auras on top.
DELETE FROM spell_pet_auras WHERE spell IN (23785, 23822, 23823, 23824, 23825);
