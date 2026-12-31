-- Undoes mount_favorites_setup.sql, once Madosprobe is offline.
DELETE s FROM centuriondevcharacters.character_spell s JOIN centuriondevcharacters.characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell IN (33388, 33391, 34090, 458, 6654, 23250, 23228, 32243, 10688);
DELETE k FROM centuriondevcharacters.character_skills k JOIN centuriondevcharacters.characters c ON c.guid = k.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND k.skill = 762;
