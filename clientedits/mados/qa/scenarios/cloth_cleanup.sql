-- After cloth.lua, once Madosprobe is offline: the orc man again, without the robe, the tabard, the cape and the wolf. The
-- shield and the weapon the scenario put away go back where they are worn, if nothing else is there.
USE centuriondevcharacters;
UPDATE characters SET gender = 0, hairStyle = 0, hairColor = 0 WHERE name = 'Madosprobe' AND online = 0;
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item IN (199990021, 199990022, 199990023);
DELETE ii FROM item_instance ii JOIN characters c ON c.guid = ii.owner_guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND ii.guid IN (199990021, 199990022, 199990023);
UPDATE character_inventory i JOIN characters c ON c.guid = i.guid JOIN item_instance ii ON ii.guid = i.item
JOIN centuriondevworld.item_template t ON t.entry = ii.itemEntry
LEFT JOIN character_inventory worn ON worn.guid = i.guid AND worn.bag = 0
  AND worn.slot = CASE t.InventoryType WHEN 14 THEN 16 WHEN 16 THEN 14 WHEN 4 THEN 3 WHEN 5 THEN 4 ELSE 15 END
SET i.slot = CASE t.InventoryType WHEN 14 THEN 16 WHEN 16 THEN 14 WHEN 4 THEN 3 WHEN 5 THEN 4 ELSE 15 END
WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot BETWEEN 23 AND 38
  AND t.InventoryType IN (4, 5, 13, 14, 16, 17, 21) AND worn.item IS NULL;
DELETE s FROM character_spell s JOIN characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell = 6653;
DELETE s FROM character_skills s JOIN characters c ON c.guid = s.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.skill = 762;
SELECT i.slot, ii.itemEntry FROM character_inventory i JOIN characters c ON c.guid = i.guid JOIN item_instance ii ON ii.guid = i.item
WHERE c.name = 'Madosprobe' AND i.bag = 0;
