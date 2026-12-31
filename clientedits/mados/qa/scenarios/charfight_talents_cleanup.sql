DELETE FROM centuriondevcharacters.character_talent WHERE guid = 200098;
INSERT INTO centuriondevcharacters.character_talent (guid, spell, talentGroup) SELECT guid, spell, talentGroup FROM centuriondevcharacters.qa_charfight_talents;
DROP TABLE centuriondevcharacters.qa_charfight_talents;
