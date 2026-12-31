-- After midair_root.lua: the character is alive again and forgets the test's spells.
DELETE k FROM centuriondevcharacters.corpse k JOIN centuriondevcharacters.characters c ON c.guid = k.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584, 47007, 62187, 31428, 68848);
UPDATE centuriondevcharacters.characters SET health = 9000, playerFlags = playerFlags & ~16 WHERE name = 'Madosprobe' AND online = 0;
DELETE s FROM centuriondevcharacters.character_spell s JOIN centuriondevcharacters.characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell IN (47007, 62187, 7, 31428, 68848);
