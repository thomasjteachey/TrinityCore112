-- After crunch.lua, only when the run was cut short: the buffs of crunch_setup.sql.
DELETE a FROM centuriondevcharacters.character_aura a JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name = 'Madosprobe' AND c.online = 0 AND a.spell IN (29338, 38688, 3238, 3639, 29061);
