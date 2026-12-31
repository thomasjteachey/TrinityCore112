-- After battle_wear_match.lua: neither the stealth Madoshunt logged in with nor a deserter's mark for leaving the arena early.
DELETE a FROM centuriondevcharacters.character_aura a
JOIN centuriondevcharacters.characters c ON c.guid = a.guid
WHERE c.name IN ('Madoshunt', 'Madosprobe') AND c.online = 0 AND a.spell IN (26013, 1784);
