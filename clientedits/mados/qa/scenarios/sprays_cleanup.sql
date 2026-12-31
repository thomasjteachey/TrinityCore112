-- Undoes sprays_setup.sql and what the runs won.
DELETE FROM centuriondevcharacters.character_inventory WHERE item IN (199990061, 199990062);
DELETE FROM centuriondevcharacters.item_instance WHERE guid IN (199990061, 199990062);
DELETE FROM centuriondevworld.game_tele WHERE id IN (299730, 299731, 299732, 299733);
DELETE s FROM centuriondevcharacters.account_spray s JOIN centuriondevcharacters.characters c ON c.account = s.account WHERE c.name = 'Madosprobe';
SELECT ROW_COUNT() AS icons_taken_back;
