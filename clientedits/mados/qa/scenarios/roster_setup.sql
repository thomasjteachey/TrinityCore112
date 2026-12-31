-- The character screen's group (roster.ps1): fourteen geared characters of the test account, parked on account 1000441
-- until the script asks for them, on the dev realm only. Looks and gear are copied from the dev realm's own characters.
-- roster_cleanup.sql takes them away again.
DELETE FROM centuriondevcharacters.character_pet WHERE owner BETWEEN 990001 AND 990014;
DELETE FROM centuriondevcharacters.character_body_shape WHERE guid BETWEEN 990001 AND 990014;
DELETE FROM centuriondevcharacters.characters WHERE guid BETWEEN 990001 AND 990014;
DROP TEMPORARY TABLE IF EXISTS centuriondevcharacters.roster_qa;
CREATE TEMPORARY TABLE centuriondevcharacters.roster_qa AS
SELECT c.*, w.id AS qa_id, w.qa_name, w.ghost FROM centuriondevcharacters.characters c JOIN (
    SELECT 990001 AS id, 200023 AS source, 'Garrok' AS qa_name, 0 AS ghost
    UNION ALL SELECT 990002, 200033, 'Velmira', 0
    UNION ALL SELECT 990003, 100401, 'Tahuro', 0
    UNION ALL SELECT 990004, 133039, 'Fizzwin', 0
    UNION ALL SELECT 990005, 200039, 'Brundar', 0
    UNION ALL SELECT 990006, 200020, 'Zulrani', 0
    UNION ALL SELECT 990007, 200021, 'Elsbeth', 0
    UNION ALL SELECT 990008, 200026, 'Ithilas', 0
    UNION ALL SELECT 990009, 11612, 'Shakra', 0
    UNION ALL SELECT 990010, 101165, 'Winowa', 0
    UNION ALL SELECT 990011, 200025, 'Corwin', 0
    UNION ALL SELECT 990012, 200043, 'Sylthea', 0
    UNION ALL SELECT 990013, 100824, 'Hilda', 0
    UNION ALL SELECT 990014, 100891, 'Jinzul', 1
) w ON c.guid = w.source;
UPDATE centuriondevcharacters.roster_qa SET guid = qa_id, account = 1000441, name = qa_name, surname = 'Roster', online = 0,
    at_login = 0, extra_flags = 0, playerFlags = IF(ghost, 16, 0), deleteInfos_Account = NULL, deleteInfos_Name = NULL, deleteDate = NULL;
ALTER TABLE centuriondevcharacters.roster_qa DROP COLUMN qa_id, DROP COLUMN qa_name, DROP COLUMN ghost;
INSERT INTO centuriondevcharacters.characters SELECT * FROM centuriondevcharacters.roster_qa;
INSERT INTO centuriondevcharacters.character_pet (id, entry, owner, modelid, level, name, slot, curhealth)
    SELECT 990001 + (SELECT MAX(id) FROM centuriondevcharacters.character_pet p2), entry, 990001, modelid, 60, 'Fang', 0, 100
    FROM centuriondevcharacters.character_pet WHERE entry = 834 LIMIT 1;
INSERT INTO centuriondevcharacters.character_body_shape VALUES (990007, 3), (990009, 4), (990012, 2);
SELECT guid, name, race, class, gender FROM centuriondevcharacters.characters WHERE guid BETWEEN 990001 AND 990014;
