-- Madosprobe for mount_favorites.lua: riding, four ground mounts, one flying mount and a companion pet.
-- Dev realm only; mount_favorites_cleanup.sql takes them away again.
UPDATE centuriondevcharacters.characters SET level = 60, health = 9000 WHERE name = 'Madosprobe' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_skills (guid, skill, value, max)
SELECT guid, 762, 300, 300 FROM centuriondevcharacters.characters WHERE name = 'Madosprobe' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT c.guid, s.id, 1, 0 FROM centuriondevcharacters.characters c JOIN (SELECT 33388 id UNION SELECT 33391 UNION SELECT 34090
    UNION SELECT 458 UNION SELECT 6654 UNION SELECT 23250 UNION SELECT 23228 UNION SELECT 32243 UNION SELECT 10688) s
WHERE c.name = 'Madosprobe' AND c.online = 0;
