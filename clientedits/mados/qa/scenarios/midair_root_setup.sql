-- Madosprobe for midair_root.lua: alive, full health, and the spells it holds, stuns and kills itself with. Dev realm only.
DELETE k FROM centuriondevcharacters.corpse k JOIN centuriondevcharacters.characters c ON c.guid = k.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM centuriondevcharacters.character_aura a JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584, 47007, 62187, 31428, 68848);
UPDATE centuriondevcharacters.characters SET health = 9000, playerFlags = playerFlags & ~16 WHERE name = 'Madosprobe' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT c.guid, s.id, 1, 0 FROM centuriondevcharacters.characters c JOIN (SELECT 47007 id UNION SELECT 62187 UNION SELECT 7 UNION SELECT 31428 UNION SELECT 68848) s
WHERE c.name = 'Madosprobe' AND c.online = 0;
