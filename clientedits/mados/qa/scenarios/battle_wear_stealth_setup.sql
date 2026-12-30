-- Madosprobe for battle_wear_look.lua, logged in stealthed: the look of a see-through character.
-- Run battle_wear_life_setup.sql afterwards: it takes the stealth off again.
DELETE k FROM centuriondevcharacters.corpse k
JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584, 15007, 1784);
UPDATE centuriondevcharacters.characters SET health = 99999, playerFlags = playerFlags & ~16
WHERE name = 'Madosprobe' AND online = 0;
INSERT INTO centuriondevcharacters.character_aura
    (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount, amount0, amount1, amount2,
     base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT guid, guid, 0, 1784, 7, 0, 1, 0, 300, -50, 0, 300, -50, -1, -1, 0, 0, 0
FROM centuriondevcharacters.characters WHERE name = 'Madosprobe' AND online = 0;
