-- Madosprobe of the private test realm (tools/tanaris/realm) as gear_paint.lua part 1 wants it: transmog off, no token, no paint.
DROP TABLE IF EXISTS rtstest_characters.character_gear_paint;
REPLACE INTO rtstest_characters.custom_transmog_settings (guid, enabled) SELECT guid, 0 FROM rtstest_characters.characters WHERE name = 'Madosprobe';
DELETE ci FROM rtstest_characters.character_inventory ci JOIN rtstest_characters.item_instance ii ON ii.guid = ci.item
JOIN rtstest_characters.characters c ON c.guid = ci.guid WHERE c.name = 'Madosprobe' AND ii.itemEntry = 201448;
