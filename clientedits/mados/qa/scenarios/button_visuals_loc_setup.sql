-- Before button_visuals_loc.lua: Madosprobe (CenturionDev guid 200098, offline) logs in stunned by
-- Hammer of Justice (853) for 75 seconds and rooted by Improved Hamstring (23694) for 5 minutes,
-- with no spell alert aura and no cooldowns. logout_time is now, because the server takes the time
-- spent logged out off a harmful aura. Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
UPDATE characters SET logout_time = UNIX_TIMESTAMP(), health = 9000 WHERE guid = 200098 AND online = 0;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 1464, 1, 0 FROM characters WHERE guid = 200098 AND online = 0;
REPLACE INTO character_action (guid, spec, button, action, type)
SELECT c.guid, s.spec, 75, 1464, 0 FROM characters c
JOIN (SELECT 0 AS spec UNION SELECT 1 UNION SELECT 2) s
WHERE c.guid = 200098 AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.guid = 200098 AND c.online = 0 AND a.spell IN (46916, 853, 23694);
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid
WHERE c.guid = 200098 AND c.online = 0;
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT guid, guid, 0, 853, 1, 0, 1, 0, 0, 0, -1, 0, 0, 75000, 75000, 0, 0, 0
FROM characters WHERE guid = 200098 AND online = 0;
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT guid, guid, 0, 23694, 1, 0, 1, 0, 0, 0, 0, 0, 0, 300000, 300000, 0, 0, 0
FROM characters WHERE guid = 200098 AND online = 0;
SELECT name, level, online, map FROM characters WHERE guid = 200098;
SELECT spell, remainTime FROM character_aura WHERE guid = 200098;
