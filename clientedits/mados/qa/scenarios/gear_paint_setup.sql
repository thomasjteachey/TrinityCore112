-- Madosprobe of the private test realm (tools/tanaris/realm) as gear_paint.lua part 1 wants it: transmog off, no token, no paint, none of part 2's items.
DROP TABLE IF EXISTS rtstest_characters.item_gear_paint;
REPLACE INTO rtstest_characters.custom_transmog_settings (guid, enabled) SELECT guid, 0 FROM rtstest_characters.characters WHERE name = 'Madosprobe';
DELETE ci FROM rtstest_characters.character_inventory ci JOIN rtstest_characters.item_instance ii ON ii.guid = ci.item
JOIN rtstest_characters.characters c ON c.guid = ci.guid WHERE c.name = 'Madosprobe' AND ii.itemEntry IN (201448, 16866, 16868, 13340, 871, 12602, 17069, 17066, 18816, 17182, 18842, 17072, 18738, 18348, 2570)
OR c.name = 'Madosprobe' AND ci.slot >= 23 AND ii.itemEntry = 16865;
