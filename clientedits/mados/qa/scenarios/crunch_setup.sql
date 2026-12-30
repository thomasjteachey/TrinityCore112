-- Before crunch.lua: Madosprobe (CenturionDev, offline) crits every time, hits four times as hard, parries 40% and blocks
-- 60% of what comes from the front, and takes a twentieth of the damage. Stock buffs with other numbers, for 8 minutes of
-- play. The Scarlet Crusade takes him for a friend (the first effect of Scarlet Illusion only: no other face), and his
-- hearthstone is ready and leads to Captain Melrache's camp in Tirisfal. The scenario takes the buffs off at its end;
-- crunch_cleanup.sql does if it never got there, and gives the hearthstone its old inn back.
USE centuriondevcharacters;
UPDATE characters SET health = 99999 WHERE name = 'Madosprobe' AND online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (29338, 38688, 3238, 3639, 29061, 17961);
INSERT INTO character_aura (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount,
    amount0, amount1, amount2, base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT c.guid, c.guid, 0, a.spell, a.mask, 0, 1, a.amount, 0, 0, a.amount - 1, -1, 0, 480000, 480000, 0, 0, 0
FROM characters c JOIN (
    SELECT 29338 AS spell, 1 AS mask, 100 AS amount     -- melee crit chance
    UNION SELECT 38688, 1, 300                          -- damage done, percent
    UNION SELECT 3238, 1, 40                            -- parry
    UNION SELECT 3639, 1, 60                            -- block
    UNION SELECT 29061, 1, -95                          -- damage taken, percent
    UNION SELECT 17961, 1, 4) a                         -- friendly
WHERE c.name = 'Madosprobe' AND c.online = 0;
UPDATE character_homebind h JOIN characters c ON c.guid = h.guid
SET h.mapId = 0, h.zoneId = 85, h.posX = 3077.99, h.posY = -559.18, h.posZ = 127.0 WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND d.spell = 8690;
SELECT c.name, c.online, a.spell, a.amount0, a.remainTime FROM characters c LEFT JOIN character_aura a ON a.guid = c.guid WHERE c.name = 'Madosprobe';
