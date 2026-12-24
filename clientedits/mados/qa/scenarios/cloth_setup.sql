-- Madosprobe for cloth.lua: an orc woman with a long ponytail that has no bones of its own, a robe, a tabard and a long
-- cape in the backpack, and a wolf she knows how to ride. cloth_cleanup.sql undoes it.
USE centuriondevcharacters;
UPDATE characters SET gender = 1, hairStyle = 0, hairColor = 2, health = 99999 WHERE name = 'Madosprobe' AND online = 0;
REPLACE INTO item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990020 + n.n, n.entry, c.guid, 1, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM characters c JOIN (SELECT 1 n, 14136 entry UNION SELECT 2, 23192 UNION SELECT 3, 3475) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
REPLACE INTO character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 34 + n.n, 199990020 + n.n FROM characters c JOIN (SELECT 1 n UNION SELECT 2 UNION SELECT 3) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
-- Not already mounted.
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell = 6653;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 6653, 1, 0 FROM characters WHERE name = 'Madosprobe' AND online = 0;
INSERT IGNORE INTO character_skills (guid, skill, value, max)
SELECT guid, 762, 75, 75 FROM characters WHERE name = 'Madosprobe' AND online = 0;
SELECT gender, hairStyle, online FROM characters WHERE name = 'Madosprobe';
