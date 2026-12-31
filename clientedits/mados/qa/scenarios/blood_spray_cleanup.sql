-- After blood_spray.lua, when Madosprobe is offline (run_blood_spray.ps1 waits for it). Can run twice.
USE centuriondevcharacters;
UPDATE characters SET extra_flags = extra_flags & ~17 WHERE name = 'Madosprobe' AND online = 0;    -- GM mode off
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item = 199990043;
DELETE i FROM item_instance i JOIN characters c ON c.guid = i.owner_guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.guid = 199990043;
UPDATE IGNORE character_inventory i JOIN characters c ON c.guid = i.guid SET i.slot = 15 WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot = 35;
SELECT c.name, c.online, i.slot, i.item FROM characters c JOIN character_inventory i ON i.guid = c.guid AND i.bag = 0 AND i.slot IN (15, 35) WHERE c.name = 'Madosprobe';
