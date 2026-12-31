-- After crunch.lua, when Madosprobe is offline (run_crunch.ps1 waits for it): his own weapon back in his hand,
-- and what a run that was cut short left of crunch_setup.sql's buffs.
USE centuriondevcharacters;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (29338, 3238, 3639, 29061);
UPDATE characters SET extra_flags = extra_flags & ~17 WHERE name = 'Madosprobe' AND online = 0;    -- GM mode off
DELETE s FROM character_spell s JOIN characters c ON c.guid = s.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND s.spell = 3127;
DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.item = 199990041;
DELETE i FROM item_instance i JOIN characters c ON c.guid = i.owner_guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.guid = 199990041;
UPDATE IGNORE character_inventory i JOIN characters c ON c.guid = i.guid SET i.slot = 15 WHERE c.name = 'Madosprobe' AND c.online = 0 AND i.bag = 0 AND i.slot = 34;
SELECT c.online, i.slot, ii.itemEntry FROM characters c JOIN character_inventory i ON i.guid = c.guid AND i.bag = 0 AND i.slot IN (15, 34)
JOIN item_instance ii ON ii.guid = i.item WHERE c.name = 'Madosprobe';
