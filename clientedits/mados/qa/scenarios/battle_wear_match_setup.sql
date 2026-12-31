-- Madoshunt for battle_wear_match.lua: alive and logged in stealthed (a warrior's stance at login would push the stealth out).
DELETE k FROM centuriondevcharacters.corpse k
JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madoshunt' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madoshunt' AND c.online = 0 AND a.spell IN (8326, 20584, 15007, 26013, 1784);
UPDATE centuriondevcharacters.characters SET health = 99999, playerFlags = playerFlags & ~16
WHERE name = 'Madoshunt' AND online = 0;
INSERT INTO centuriondevcharacters.character_aura
    (guid, casterGuid, itemGuid, spell, effectMask, recalculateMask, stackCount, amount0, amount1, amount2,
     base_amount0, base_amount1, base_amount2, maxDuration, remainTime, remainCharges, critChance, applyResilience)
SELECT guid, guid, 0, 1784, 7, 0, 1, 0, 300, -30, 0, 300, -30, -1, -1, 0, 0, 0
FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
