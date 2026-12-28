-- For qa_buildings_drive.sh, on the test realm: level sand in the middle, a view of the Alliance Core, and Madosprobe free of its last match.
DELETE b FROM rtstest_characters.character_battleground_data b JOIN rtstest_characters.characters c ON c.guid = b.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
DELETE FROM game_tele WHERE id IN (299720, 299722, 299723, 299724);
INSERT INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES
(299720, -8365, -3010, 9.2, 0, 1620, 'TrtFlat'), (299722, -9270, -3010, 20, 3.14159, 1620, 'TrtCore'), (299723, -8635, -2985, 13, 1.07, 1620, 'TrtMine'), (299724, -9307, -3010, 11.5, 3.14159, 1620, 'TrtAtCore');
