-- Undoes charfight_moves_setup.sql.
UPDATE centuriondevcharacters.characters c JOIN centuriondevcharacters.qa_charfight_moves q ON q.guid = c.guid SET c.equipmentCache = q.equipmentCache, c.playerFlags = q.playerFlags, c.class = q.class, c.level = q.level;
DROP TABLE IF EXISTS centuriondevcharacters.qa_charfight_moves;
DELETE FROM centuriondevcharacters.character_talent WHERE guid = 200290;
INSERT INTO centuriondevcharacters.character_talent (guid, spell, talentGroup) SELECT guid, spell, talentGroup FROM centuriondevcharacters.qa_charfight_moves_talents;
DROP TABLE IF EXISTS centuriondevcharacters.qa_charfight_moves_talents;
