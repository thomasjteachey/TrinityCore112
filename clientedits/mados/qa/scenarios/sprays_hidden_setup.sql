-- An Invisibility Potion in Madosprobe's backpack for sprays_hidden.lua. It is drunk in the run; sprays_cleanup.sql takes
-- one that was not.
DELETE FROM centuriondevcharacters.character_inventory WHERE item = 199990061;
REPLACE INTO centuriondevcharacters.item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990061, 9172, c.guid, 1, '-1 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM centuriondevcharacters.characters c WHERE c.name = 'Madosprobe' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 37, 199990061 FROM centuriondevcharacters.characters c WHERE c.name = 'Madosprobe' AND c.online = 0;
SELECT COUNT(*) AS potions FROM centuriondevcharacters.character_inventory WHERE item = 199990061;
