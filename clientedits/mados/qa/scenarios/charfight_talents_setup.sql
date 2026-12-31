-- For charfight_talents.ps1: Madosprobe, a warrior with a shield, has a whole Arms build. ..._cleanup.sql undoes it.
CREATE TABLE IF NOT EXISTS centuriondevcharacters.qa_charfight_talents (guid INT UNSIGNED, spell MEDIUMINT UNSIGNED, talentGroup TINYINT UNSIGNED, PRIMARY KEY (guid, spell, talentGroup));
INSERT IGNORE INTO centuriondevcharacters.qa_charfight_talents SELECT guid, spell, talentGroup FROM centuriondevcharacters.character_talent WHERE guid = 200098;
DELETE FROM centuriondevcharacters.character_talent WHERE guid = 200098;
INSERT INTO centuriondevcharacters.character_talent (guid, spell, talentGroup)
SELECT c.guid, t.spell, c.activeTalentGroup FROM centuriondevcharacters.characters c JOIN (SELECT 12163 spell UNION SELECT 12292 UNION SELECT 12294 UNION SELECT 12296 UNION SELECT 12318 UNION SELECT 12323 UNION SELECT 12659
UNION SELECT 12679 UNION SELECT 12697 UNION SELECT 12785 UNION SELECT 12856 UNION SELECT 12867 UNION SELECT 12963 UNION SELECT 13002 UNION SELECT 13048 UNION SELECT 16463 UNION SELECT 16492 UNION SELECT 16494 UNION SELECT 23695) t WHERE c.guid = 200098;
