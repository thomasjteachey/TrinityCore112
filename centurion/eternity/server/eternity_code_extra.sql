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
-- Hunter, shaman and druid: stock scripts that answer to 3.3.5's version of the spell, or that an Eternity script takes the place of.
DELETE FROM spell_script_names WHERE spell_id = 415423 AND ScriptName = 'spell_hun_ascpect_of_the_viper';
DELETE FROM spell_script_names WHERE spell_id = 13161 AND ScriptName = 'spell_hun_aspect_of_the_beast';
DELETE FROM spell_script_names WHERE spell_id = 781 AND ScriptName = 'spell_hun_disengage';
DELETE FROM spell_script_names WHERE spell_id = 1742 AND ScriptName = 'spell_hun_pet_cower';
DELETE FROM spell_script_names WHERE spell_id = -1064 AND ScriptName = 'spell_sha_chain_heal';
DELETE FROM spell_script_names WHERE ABS(spell_id) IN (408438, 1400013, 1400014) AND ScriptName = 'spell_sha_lightning_overload';
DELETE FROM spell_script_names WHERE spell_id = 16246 AND ScriptName = 'spell_sha_clearcasting';
DELETE FROM spell_script_names WHERE spell_id = 6474 AND ScriptName = 'spell_sha_earthbind_totem';
DELETE FROM spell_script_names WHERE spell_id = -1079 AND ScriptName = 'spell_dru_rip';
DELETE FROM spell_script_names WHERE spell_id = 22812 AND ScriptName = 'spell_dru_barkskin';
DELETE FROM spell_script_names WHERE spell_id = 24932 AND ScriptName = 'spell_dru_leader_of_the_pack';
DELETE FROM spell_script_names WHERE spell_id BETWEEN 417057 AND 417068 AND ScriptName = 'spell_dru_t10_restoration_4p_bonus';
-- Summon Hawk: the hawk's own behaviour (npc_ety_hun_hawk).
UPDATE creature_template SET AIName = '', ScriptName = 'npc_ety_hun_hawk' WHERE entry = 264850;
-- Improved Aspect of the Monkey: the pet has the dodge while the hunter has the talent; spell_ety_hun_monkey_pet gives the amount.
DELETE FROM spell_pet_auras WHERE spell IN (19549, 19550, 19551);
INSERT INTO spell_pet_auras (spell, effectId, pet, aura) VALUES (19549, 1, 0, 1411001), (19550, 1, 0, 1411001), (19551, 1, 0, 1411001);

-- Teleport: Gurubashi has the Mage family, but every tournament character gets it.
-- Run after the class conversion so resets restore it and migration preserves
-- learned copies, including world characters' rewards from quest 60002.
DELETE FROM eternity_old_class_spell WHERE spell = 91001;
INSERT INTO playercreateinfo_spell_custom_tournament (racemask, classmask, Spell, Note)
VALUES (0, 0, 91001, 'ALL: Teleport: Gurubashi')
ON DUPLICATE KEY UPDATE Spell = 91001;

-- Talent 3440 grants Forever's Cat leap alongside the existing Feral Charge.
-- The core restores dependent spells at login and removes them with the talent.
INSERT INTO spell_learn_spell (entry, SpellID, Active)
VALUES (1238122, 414924, 1)
ON DUPLICATE KEY UPDATE Active = 1;

-- The class conversion removes Centurion's direct weapon coats. Restore the
-- level-60 applications for tournament rogues on creation, login and reset.
-- Deadly V is 25351 (enchant 2630), distinct from recipe 25347 and proc 25349.
INSERT IGNORE INTO playercreateinfo_spell_custom_tournament (racemask, classmask, Spell, Note) VALUES
    (0, 8, 11202, 'Eternity: Crippling Poison II'),
    (0, 8, 11340, 'Eternity: Instant Poison VI'),
    (0, 8, 11399, 'Eternity: Mind-numbing Poison III'),
    (0, 8, 13227, 'Eternity: Wound Poison IV'),
    (0, 8, 25351, 'Eternity: Deadly Poison V');

-- Match the tournament spell name staged by tools/stage_eat.py.
UPDATE playercreateinfo_spell_custom_tournament SET Note = 'Eat'
WHERE racemask = 0 AND classmask = 0 AND Spell = 29073 AND Note = 'Food';
