-- After second_moon.lua (once the character is offline): Madosprobe is level 60 again, alive, out of Ulduar.
DELETE g FROM centuriondevcharacters.character_instance g
JOIN centuriondevcharacters.characters c ON c.guid = g.guid
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE k FROM centuriondevcharacters.corpse k
JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584);
UPDATE centuriondevcharacters.characters SET health = 99999, playerFlags = playerFlags & ~16
WHERE name = 'Madosprobe' AND online = 0;
UPDATE centuriondevcharacters.characters SET level = 60, map = 0, instance_id = 0, position_x = 1781.2, position_y = 344.5, position_z = -62.2, orientation = 6.09
WHERE name = 'Madosprobe' AND online = 0;
