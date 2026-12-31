-- Madosprobe for dropped_weapons.lua: alive, healthy, the dagger in its hand (a run that was cut short leaves it in the
-- backpack) and the hearthstone ready. Nothing to undo afterwards.
USE centuriondevcharacters;
DELETE k FROM corpse k JOIN characters c ON c.guid = k.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (8326, 20584);
DELETE s FROM character_spell_cooldown s JOIN characters c ON c.guid = s.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
UPDATE characters SET health = 99999, playerFlags = playerFlags & ~16 WHERE name = 'Madosprobe' AND online = 0;
UPDATE character_inventory i JOIN item_instance t ON t.guid = i.item JOIN characters c ON c.guid = i.guid
SET i.bag = 0, i.slot = 15 WHERE c.name = 'Madosprobe' AND c.online = 0 AND t.itemEntry = 93803;
