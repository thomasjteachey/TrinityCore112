-- Madosprobe knows how to ride a wolf (test realm only: rts-qa.ps1 runs this in rtstest_world).
INSERT IGNORE INTO rtstest_characters.character_spell (guid, spell, active, disabled)
SELECT guid, 6653, 1, 0 FROM rtstest_characters.characters WHERE name = 'Madosprobe' AND online = 0;
INSERT IGNORE INTO rtstest_characters.character_skills (guid, skill, value, max)
SELECT guid, 762, 75, 75 FROM rtstest_characters.characters WHERE name = 'Madosprobe' AND online = 0;
DELETE FROM game_tele WHERE id = 299720;
INSERT INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (299720, -8365, -3010, 9.2, 0, 1620, 'TrtFlat');
