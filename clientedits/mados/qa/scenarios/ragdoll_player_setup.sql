-- Madosprobe for ragdoll_player.lua: alive, with health for a few blows. The Sentinel attacks during the
-- loading screen already, so at 1 health it was dead before the first screenshot.
DELETE k FROM centuriondevcharacters.corpse k
JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584);
UPDATE centuriondevcharacters.characters SET health = 1400, playerFlags = playerFlags & ~16
WHERE name = 'Madosprobe' AND online = 0;
