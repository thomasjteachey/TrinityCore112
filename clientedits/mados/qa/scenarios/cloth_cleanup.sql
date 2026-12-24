-- After cloth.lua, once Madosprobe is offline: the orc man again, armed, without the robe, the tabard and the wolf.
USE centuriondevcharacters;
UPDATE characters SET gender = 0, hairStyle = 0, hairColor = 0 WHERE name = 'Madosprobe' AND online = 0;
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item IN (199990021, 199990022);
DELETE ii FROM item_instance ii JOIN characters c ON c.guid = ii.owner_guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND ii.guid IN (199990021, 199990022);
UPDATE character_inventory i JOIN characters c ON c.guid = i.guid JOIN item_instance ii ON ii.guid = i.item
JOIN centuriondevworld.item_template t ON t.entry = ii.itemEntry
SET i.slot = CASE t.InventoryType WHEN 13 THEN 15 WHEN 14 THEN 16 WHEN 16 THEN 14 WHEN 4 THEN 3 ELSE i.slot END
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND ii.itemEntry IN (93803, 92377, 93756, 6125);
DELETE s FROM character_spell s JOIN characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell = 6653;
SELECT i.slot, ii.itemEntry FROM character_inventory i JOIN characters c ON c.guid = i.guid JOIN item_instance ii ON ii.guid = i.item
WHERE c.name = 'Madosprobe' AND i.bag = 0;
