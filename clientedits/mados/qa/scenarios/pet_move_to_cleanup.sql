-- After pet_move_to.lua: Madoshunt has no pet again (run once the character is offline).
DELETE p FROM centuriondevcharacters.character_pet p
JOIN centuriondevcharacters.characters c ON c.guid = p.owner
WHERE c.name = 'Madoshunt' AND c.online = 0;
DELETE FROM centuriondevcharacters.pet_spell WHERE guid = 3999001;
DELETE FROM centuriondevcharacters.pet_spell_cooldown WHERE guid = 3999001;
DELETE FROM centuriondevcharacters.pet_aura WHERE guid = 3999001;
