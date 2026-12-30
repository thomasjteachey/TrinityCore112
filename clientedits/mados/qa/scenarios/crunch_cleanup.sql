-- After crunch.lua: the hearthstone's old inn (Durotar), and what a run that was cut short left of crunch_setup.sql's buffs.
USE centuriondevcharacters;
UPDATE character_homebind h JOIN characters c ON c.guid = h.guid
SET h.mapId = 1, h.zoneId = 14, h.posX = -618.518, h.posY = -4251.67, h.posZ = 38.718 WHERE c.name = 'Madosprobe';
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (29338, 38688, 3238, 3639, 29061, 17961);
SELECT h.* FROM character_homebind h JOIN characters c ON c.guid = h.guid WHERE c.name = 'Madosprobe';
