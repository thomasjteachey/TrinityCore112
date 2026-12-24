-- Madosprobe for cloth.lua: an orc woman with hair down to her hips, no weapons on her back, a robe and a tabard in the
-- backpack, and a wolf to ride. cloth_cleanup.sql undoes it.
USE centuriondevcharacters;
UPDATE characters SET gender = 1, hairStyle = 1, hairColor = 2, health = 99999 WHERE name = 'Madosprobe' AND online = 0;
REPLACE INTO item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990020 + n.n, n.entry, c.guid, 1, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM characters c JOIN (SELECT 1 n, 14136 entry UNION SELECT 2, 23192) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
REPLACE INTO character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 34 + n.n, 199990020 + n.n FROM characters c JOIN (SELECT 1 n UNION SELECT 2) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
-- the weapon and the shield hang on the back, over the cloak: into the backpack
UPDATE character_inventory i JOIN characters c ON c.guid = i.guid SET i.slot = i.slot + 18
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot IN (15, 16);
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT guid, 6653, 1, 0 FROM characters WHERE name = 'Madosprobe' AND online = 0;
SELECT gender, hairStyle, online FROM characters WHERE name = 'Madosprobe';
