-- After ragdoll_player.lua: Madosprobe is alive again, at full health, with no corpse and no ghost
-- (run once the character is offline; the other scenarios use this character too).
DELETE k FROM centuriondevcharacters.corpse k
JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584);
UPDATE centuriondevcharacters.characters SET health = 99999, playerFlags = playerFlags & ~16
WHERE name = 'Madosprobe' AND online = 0;
