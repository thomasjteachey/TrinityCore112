-- Before cooldown_viewer.lua: Madosprobe (CenturionDev guid 200098, offline) knows the warrior
-- spells the scenario casts and a few more of the Cooldown Viewer's rows, hits with any weapon
-- (300 skill; at 1 every swing misses), logs in with full rage, has no cooldown running and none
-- of the buffs the scenario waits for. Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT c.guid, s.spell, 1, 0 FROM characters c
JOIN (SELECT 78 AS spell UNION SELECT 100 UNION SELECT 355 UNION SELECT 772 UNION SELECT 871 UNION SELECT 1680
      UNION SELECT 1715 UNION SELECT 1719 UNION SELECT 2458 UNION SELECT 2687 UNION SELECT 5246 UNION SELECT 6343 UNION SELECT 6552
      UNION SELECT 6673 UNION SELECT 7384 UNION SELECT 18499 UNION SELECT 20230 UNION SELECT 20252) s
WHERE c.guid = 200098 AND c.online = 0;
UPDATE character_skills k JOIN characters c ON c.guid = k.guid SET k.value = 300, k.max = 300
WHERE c.guid = 200098 AND c.online = 0 AND k.skill IN (43, 44, 54, 55, 162, 172, 173);
UPDATE characters SET power2 = 1000 WHERE guid = 200098 AND online = 0;
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid
WHERE c.guid = 200098 AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.guid = 200098 AND c.online = 0 AND a.spell IN (2687, 29131, 18499, 6673);
SELECT name, level, online, map FROM characters WHERE guid = 200098;
SELECT GROUP_CONCAT(spell ORDER BY spell) FROM character_spell WHERE guid = 200098;
