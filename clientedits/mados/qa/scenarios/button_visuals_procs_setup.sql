-- Before button_visuals_procs.lua: Madosprobe (CenturionDev guid 200098, offline) has every proc
-- aura Centurion ships a spell alert for (build_spell_alert_data.py, CENTURION) for ten minutes, and
-- knows one spell of each class they light up: Smite, Flash Heal, Shadow Bolt, Wrath, Lightning
-- Bolt and Holy Nova, on Battle Stance buttons 7-12. Undo with button_visuals_procs_teardown.sql.
-- Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
UPDATE characters SET logout_time = UNIX_TIMESTAMP(), health = 9000 WHERE guid = 200098 AND online = 0;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT c.guid, s.spell, 1, 0 FROM characters c JOIN (SELECT 585 AS spell UNION SELECT 2061 UNION SELECT 695 UNION SELECT 5176 UNION SELECT 403 UNION SELECT 15237) s
WHERE c.guid = 200098 AND c.online = 0;
REPLACE INTO character_action (guid, spec, button, action, type)
SELECT c.guid, s.spec, b.button, b.action, 0 FROM characters c
JOIN (SELECT 0 AS spec UNION SELECT 1 UNION SELECT 2) s
JOIN (SELECT 78 AS button, 585 AS action UNION SELECT 79, 2061 UNION SELECT 80, 695 UNION SELECT 81, 5176 UNION SELECT 82, 403 UNION SELECT 83, 15237) b
WHERE c.guid = 200098 AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.guid = 200098 AND c.online = 0 AND a.spell IN (12536, 22008, 16870, 69369, 16246, 89745, 81314, 81315, 90383, 17941, 21887, 90401, 46916, 853, 23694);
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT c.guid, c.guid, 0, a.spell, a.mask, 0, 1, a.a0, a.a1, a.a2, a.a0 - 1, a.a1 - 1, a.a2 - 1, 600000, 600000, a.charges, 0, 0
FROM characters c JOIN (
    SELECT 12536 AS spell, 1 AS mask, -1000 AS a0, 0 AS a1, 0 AS a2, 1 AS charges   -- Clearcasting
    UNION ALL SELECT 22008, 3, -10000, 1, 0, 0   -- Netherwind Focus
    UNION ALL SELECT 16870, 1, -100, 0, 0, 1   -- Clearcasting
    UNION ALL SELECT 69369, 5, -100, 0, -500, 1   -- Predator's Swiftness
    UNION ALL SELECT 16246, 1, -100, 0, 0, 1   -- Clearcasting
    UNION ALL SELECT 89745, 7, -20, -500, -100, 1   -- Blurry
    UNION ALL SELECT 81314, 3, -500, -100, 0, 1   -- Righteous Surge
    UNION ALL SELECT 81315, 3, -500, -100, 0, 1   -- Gracious Surge
    UNION ALL SELECT 90383, 3, -100, 25, 0, 1   -- Kindled Zeal
    UNION ALL SELECT 17941, 1, -100, 0, 0, 0   -- Shadow Trance
    UNION ALL SELECT 21887, 1, -50, 0, 0, 1   -- Warrior's Wrath
    UNION ALL SELECT 90401, 1, -100, 0, 0, 1   -- Clearcasting
) a WHERE c.guid = 200098 AND c.online = 0;
SELECT name, level, online, map FROM characters WHERE guid = 200098;
SELECT spell, effectMask, amount0, remainTime, remainCharges FROM character_aura WHERE guid = 200098;
