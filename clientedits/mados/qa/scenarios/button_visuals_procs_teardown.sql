-- After button_visuals_procs.lua: takes back what button_visuals_procs_setup.sql gave Madosprobe.
USE centuriondevcharacters;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid WHERE c.guid = 200098 AND c.online = 0 AND a.spell IN (12536, 22008, 16870, 69369, 16246, 89745, 81314, 81315, 90383, 17941, 21887, 90401);
DELETE s FROM character_spell s JOIN characters c ON c.guid = s.guid WHERE c.guid = 200098 AND c.online = 0 AND s.spell IN (585, 2061, 695, 5176, 403, 15237);
DELETE b FROM character_action b JOIN characters c ON c.guid = b.guid WHERE c.guid = 200098 AND c.online = 0 AND b.button BETWEEN 78 AND 83 AND b.action IN (585, 2061, 695, 5176, 403, 15237);
SELECT COUNT(*) AS auras_left FROM character_aura WHERE guid = 200098 AND spell IN (12536, 22008, 16870, 69369, 16246, 89745, 81314, 81315, 90383, 17941, 21887, 90401);
SELECT COUNT(*) AS spells_left FROM character_spell WHERE guid = 200098 AND spell IN (585, 2061, 695, 5176, 403, 15237);
