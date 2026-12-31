-- Two Random Spray boxes in Madosprobe's backpack and the places sprays_drive.sh sends the characters to.
-- sprays_cleanup.sql takes it back.
DELETE FROM centuriondevcharacters.character_inventory WHERE item IN (199990061, 199990062);
REPLACE INTO centuriondevcharacters.item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990060 + n.n, 35721, c.guid, 1, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2) n WHERE c.name = 'Madosprobe' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 36 + n.n, 199990060 + n.n FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
UPDATE centuriondevcharacters.characters SET health = 99999 WHERE name IN ('Madosprobe', 'Madoshunt') AND online = 0;
DELETE FROM centuriondevworld.game_tele WHERE id IN (299730, 299731, 299732, 299733);
INSERT INTO centuriondevworld.game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES
(299730, 1936.4, 1571.2, 83.4, 0, 0, 'SprayZombie'),
(299731, 1843.5, 1590, 290, 0, 0, 'SprayFall'),
(299732, 1642.1, 239.8, 63.2, 0, 0, 'SprayHall'),
(299733, 1774.2, 238.1, 61, 0, 0, 'SprayWall');
SELECT name, online, health FROM centuriondevcharacters.characters WHERE name IN ('Madosprobe', 'Madoshunt');
