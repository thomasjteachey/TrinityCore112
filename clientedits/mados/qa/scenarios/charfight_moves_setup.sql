-- For charfight_moves.ps1: Madoshunt has a crossbow, and Madosshape is a rogue with two daggers and the talents
-- of one of the owner's (Assassination with Cold Blood and Improved Backstab). Only what the character
-- list shows is changed; ..._cleanup.sql undoes it.
CREATE TABLE IF NOT EXISTS centuriondevcharacters.qa_charfight_moves (guid INT UNSIGNED PRIMARY KEY, equipmentCache LONGTEXT, playerFlags INT UNSIGNED, class TINYINT UNSIGNED, level TINYINT UNSIGNED);
INSERT IGNORE INTO centuriondevcharacters.qa_charfight_moves SELECT guid, equipmentCache, playerFlags, class, level FROM centuriondevcharacters.characters WHERE guid IN (200099, 200290);
UPDATE centuriondevcharacters.characters SET equipmentCache = '202818 0 201226 0 202821 0 203257 0 202819 0 202827 0 202844 0 202816 0 202822 0 202817 0 202824 0 202825 0 200995 0 201345 0 202826 0 201722 0 0 0 201117 0 0 0 0 0 0 0 0 0 0 0 ' WHERE guid = 200099 AND online = 0;
UPDATE centuriondevcharacters.characters SET class = 4, level = 60, equipmentCache = '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 18816 0 18805 0 0 0 0 0 0 0 0 0 0 0 0 0 ' WHERE guid = 200290 AND online = 0;
CREATE TABLE IF NOT EXISTS centuriondevcharacters.qa_charfight_moves_talents (guid INT UNSIGNED, spell MEDIUMINT UNSIGNED, talentGroup TINYINT UNSIGNED, PRIMARY KEY (guid, spell, talentGroup));
INSERT IGNORE INTO centuriondevcharacters.qa_charfight_moves_talents SELECT guid, spell, talentGroup FROM centuriondevcharacters.character_talent WHERE guid = 200290;
DELETE FROM centuriondevcharacters.character_talent WHERE guid = 200290;
INSERT INTO centuriondevcharacters.character_talent (guid, spell, talentGroup)
SELECT c.guid, t.spell, c.activeTalentGroup FROM centuriondevcharacters.characters c JOIN (SELECT 13788 spell UNION SELECT 13792 UNION SELECT 13865 UNION SELECT 13971 UNION SELECT 14064 UNION SELECT 14075 UNION SELECT 14116 UNION SELECT 14137 UNION SELECT 14142
UNION SELECT 14161 UNION SELECT 14164 UNION SELECT 14167 UNION SELECT 14177 UNION SELECT 14179 UNION SELECT 14194 UNION SELECT 81302 UNION SELECT 81500 UNION SELECT 90219) t WHERE c.guid = 200290;
