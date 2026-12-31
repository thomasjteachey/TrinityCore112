-- Before blood_spray.lua: Madosprobe (CenturionDev, offline) alive, no ghost, GM mode off, and an axe in the hand; the
-- joint of meat the realm gives him waits in the backpack. blood_spray_cleanup.sql puts it back.
USE centuriondevcharacters;
DELETE k FROM corpse k JOIN characters c ON c.guid = k.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584, 15007, 58984);
UPDATE characters SET health = 99999, playerFlags = playerFlags & ~16, extra_flags = extra_flags & ~17 WHERE name = 'Madosprobe' AND online = 0;
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item = 199990043;
REPLACE INTO item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990043, 12798, guid, 1, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM characters WHERE name = 'Madosprobe' AND online = 0;
UPDATE character_inventory i JOIN characters c ON c.guid = i.guid SET i.slot = 35 WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot = 15;
INSERT INTO character_inventory (guid, bag, slot, item) SELECT guid, 0, 15, 199990043 FROM characters WHERE name = 'Madosprobe' AND online = 0;
SELECT c.name, c.online, i.slot, i.item FROM characters c JOIN character_inventory i ON i.guid = c.guid AND i.bag = 0 AND i.slot IN (15, 35) WHERE c.name = 'Madosprobe';
