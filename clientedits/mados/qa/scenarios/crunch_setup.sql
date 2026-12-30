-- Before crunch.lua: Madosprobe (CenturionDev, offline) crits every time, hits four times as hard, parries 40% and blocks
-- 60% of what comes from the front, and takes a twentieth of the damage. Stock buffs with other numbers, for 8 minutes of
-- play; the scenario takes them off at its end, and crunch_cleanup.sql does if it never got there.
USE centuriondevcharacters;
UPDATE characters SET health = 99999 WHERE name = 'Madosprobe' AND online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (29338, 38688, 3238, 3639, 29061);
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT c.guid, c.guid, 0, a.spell, a.mask, 0, 1, a.amount, 0, 0, a.amount - 1, -1, 0, 480000, 480000, 0, 0, 0
FROM characters c JOIN (
    SELECT 29338 AS spell, 1 AS mask, 100 AS amount     -- melee crit chance
    UNION SELECT 38688, 1, 300                          -- damage done, percent
    UNION SELECT 3238, 1, 40                            -- parry
    UNION SELECT 3639, 1, 60                            -- block
    UNION SELECT 29061, 1, -95) a                       -- damage taken, percent
WHERE c.name = 'Madosprobe' AND c.online = 0;
SELECT c.name, c.online, a.spell, a.amount0, a.remainTime FROM characters c LEFT JOIN character_aura a ON a.guid = c.guid WHERE c.name = 'Madosprobe';
