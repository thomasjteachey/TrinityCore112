-- A run that quit inside a match leaves the character tied to it, and ".rts start" then refuses it.
DELETE b FROM centuriondevcharacters.character_battleground_data b JOIN centuriondevcharacters.characters c ON c.guid = b.guid WHERE c.name = 'Madosprobe' AND c.online = 0;
-- Flat sand in the middle of the battlefield, for tanaris_workshop_drive.sh.
DELETE FROM centuriondevworld.game_tele WHERE id = 299720;
INSERT INTO centuriondevworld.game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (299720, -8365, -3010, 9.2, 0, 1620, 'TrtFlat');
DELETE FROM centuriondevworld.game_tele WHERE id = 299721;
INSERT INTO centuriondevworld.game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (299721, -7166.45, -3760.62, 9.6, 2.5, 1620, 'TrtGadget');
