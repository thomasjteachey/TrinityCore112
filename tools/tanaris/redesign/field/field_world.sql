-- The War for Tanaris' neutral camps, the hero's banner and the scripts of the hero's spells. Run on a world database, as often as you like;
-- field_world_undo.sql takes it out. The spells themselves: hero_rows.py. Copies of Tanaris' own creatures, which give nothing: no loot,
-- no experience. How tough each is, is here (HealthModifier, DamageModifier): it takes the match's level when it is spawned.
DELETE FROM creature_template WHERE entry BETWEEN 900140 AND 900152;
DELETE FROM creature_equip_template WHERE CreatureID BETWEEN 900140 AND 900152;
DROP TEMPORARY TABLE IF EXISTS war_camp;
CREATE TEMPORARY TABLE war_camp (stock INT UNSIGNED PRIMARY KEY, entry INT UNSIGNED, health FLOAT, damage FLOAT, title CHAR(100));
INSERT INTO war_camp VALUES
(5426, 900140, 1.3, 1.6, 'Blisterpaw Hyena'), (5427, 900141, 2.5, 2.2, 'Rabid Blisterpaw'),
(5618, 900142, 2.2, 2.4, 'Wastewander Bandit'), (5616, 900143, 2.0, 2.4, 'Wastewander Thief'), (5615, 900144, 2.0, 2.8, 'Wastewander Rogue'), (5617, 900145, 2.4, 1.0, 'Wastewander Shadow Mage'),
(5471, 900146, 2.8, 3.0, 'Dunemaul Ogre'), (5474, 900147, 3.2, 3.8, 'Dunemaul Brute'), (5472, 900148, 4.0, 3.4, 'Dunemaul Enforcer'), (5475, 900149, 3.6, 1.0, 'Dunemaul Warlock'),
(5470, 900150, 36, 13, 'Raging Dune Smasher'),
(14752, 900151, 1, 0, 'War Banner'), (14751, 900152, 1, 0, 'War Banner');
DROP TEMPORARY TABLE IF EXISTS war_camp_rows;
CREATE TEMPORARY TABLE war_camp_rows SELECT t.* FROM creature_template t JOIN war_camp c ON c.stock = t.entry;
UPDATE war_camp_rows t JOIN war_camp c ON c.stock = t.entry SET t.entry = c.entry, t.name = c.title, t.subname = '', t.HealthModifier = c.health, t.DamageModifier = c.damage,
 t.difficulty_entry_1 = 0, t.difficulty_entry_2 = 0, t.difficulty_entry_3 = 0, t.minlevel = 60, t.maxlevel = 60, t.`exp` = 0, t.faction = 14, t.npcflag = 0, t.gossip_menu_id = 0,
 t.lootid = 0, t.pickpocketloot = 0, t.skinloot = 0, t.mingold = 0, t.maxgold = 0, t.ExperienceModifier = 0, t.RegenHealth = 1, t.MovementType = 0, t.unit_flags = 0,
 t.AIName = '', t.ScriptName = 'npc_rts_camp', t.VerifiedBuild = 0;
-- The banner only stands there: 0x2000302 not attackable, not selectable.
UPDATE war_camp_rows SET faction = 35, unit_flags = 0x2000302, AIName = 'NullCreatureAI', ScriptName = '', scale = 1.5 WHERE entry IN (900151, 900152);
INSERT INTO creature_template SELECT * FROM war_camp_rows;
INSERT INTO creature_equip_template (CreatureID, ID, ItemID1, ItemID2, ItemID3, VerifiedBuild) SELECT c.entry, e.ID, e.ItemID1, e.ItemID2, e.ItemID3, 0 FROM creature_equip_template e JOIN war_camp c ON c.stock = e.CreatureID WHERE e.ID = 1;
DROP TEMPORARY TABLE war_camp, war_camp_rows;
DELETE FROM spell_script_names WHERE spell_id BETWEEN 95550 AND 95555;
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95550, 'spell_rts_power'), (95551, 'spell_rts_power'), (95552, 'spell_rts_power'), (95553, 'spell_rts_power'),
 (95550, 'spell_rts_power_aura'), (95551, 'spell_rts_power_aura'), (95554, 'spell_rts_shell');
