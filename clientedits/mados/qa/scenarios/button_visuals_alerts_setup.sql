-- Before button_visuals_alerts.lua: Madosprobe (CenturionDev guid 200098, offline) knows Slam,
-- Bloodrage and Berserker Rage and has them on the Battle Stance bar (buttons 4-6, next to Attack,
-- Heroic Strike and Blood Fury); Bloodrage has about 5 minutes of cooldown left and Berserker Rage
-- about 40 seconds; and the Slam! proc aura (46916, the Bloodsurge proc) is on him for 48 seconds.
-- No loss of control. Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
UPDATE characters SET logout_time = UNIX_TIMESTAMP(), health = 9000 WHERE guid = 200098 AND online = 0;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 1464, 1, 0 FROM characters WHERE guid = 200098 AND online = 0;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 2687, 1, 0 FROM characters WHERE guid = 200098 AND online = 0;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 18499, 1, 0 FROM characters WHERE guid = 200098 AND online = 0;
REPLACE INTO character_action (guid, spec, button, action, type)
SELECT c.guid, s.spec, b.button, b.action, 0 FROM characters c
JOIN (SELECT 0 AS spec UNION SELECT 1 UNION SELECT 2) s
JOIN (SELECT 75 AS button, 1464 AS action UNION SELECT 76, 2687 UNION SELECT 77, 18499) b
WHERE c.guid = 200098 AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.guid = 200098 AND c.online = 0 AND a.spell IN (46916, 853, 23694);
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid
WHERE c.guid = 200098 AND c.online = 0;
INSERT INTO character_spell_cooldown (guid, spell, item, time, categoryId, categoryEnd)
SELECT guid, 2687, 0, UNIX_TIMESTAMP() + 330, 0, 0 FROM characters WHERE guid = 200098 AND online = 0;
INSERT INTO character_spell_cooldown (guid, spell, item, time, categoryId, categoryEnd)
SELECT guid, 18499, 0, UNIX_TIMESTAMP() + 75, 0, 0 FROM characters WHERE guid = 200098 AND online = 0;
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT guid, guid, 0, 46916, 1, 0, 1, -100, 0, 0, -101, 0, 0, 48000, 48000, 1, 0, 0
FROM characters WHERE guid = 200098 AND online = 0;
SELECT name, level, online, map FROM characters WHERE guid = 200098;
SELECT spell, remainTime FROM character_aura WHERE guid = 200098;
SELECT spell, time - UNIX_TIMESTAMP() AS seconds_left FROM character_spell_cooldown WHERE guid = 200098;
