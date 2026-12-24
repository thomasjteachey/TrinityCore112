-- After cloth.lua, once Madosprobe is offline: the orc man again, without the robe, the tabard, the cape and the wolf, and
-- with the cloak, the weapon and the shield of the field kit (93756, 93803, 92377) again: it is the
-- realm's loan, and the realm destroys any piece that is taken off.
USE centuriondevcharacters;
UPDATE characters SET gender = 0, hairStyle = 0, hairColor = 0 WHERE name = 'Madosprobe' AND online = 0;
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item IN (199990021, 199990022, 199990023);
DELETE ii FROM item_instance ii JOIN characters c ON c.guid = ii.owner_guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND ii.guid IN (199990021, 199990022, 199990023);
DELETE ii, i FROM item_instance ii JOIN character_inventory i ON i.item = ii.guid JOIN characters c ON c.guid = i.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot IN (14, 15, 16);
REPLACE INTO item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, durability, text)
SELECT 199990010 + n.slot, n.entry, c.guid, 1, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', t.MaxDurability, ''
FROM characters c JOIN (SELECT 14 slot, 93756 entry UNION SELECT 15, 93803 UNION SELECT 16, 92377) n
JOIN centuriondevworld.item_template t ON t.entry = n.entry WHERE c.name = 'Madosprobe' AND c.online = 0;
REPLACE INTO character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, n.slot, 199990010 + n.slot FROM characters c JOIN (SELECT 14 slot UNION SELECT 15 UNION SELECT 16) n
WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell = 6653;
DELETE s FROM character_spell s JOIN characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell = 6653;
DELETE s FROM character_skills s JOIN characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.skill = 762;
SELECT i.slot, ii.itemEntry FROM character_inventory i JOIN characters c ON c.guid = i.guid JOIN item_instance ii ON ii.guid = i.item
WHERE c.name = 'Madosprobe' AND i.bag = 0;
