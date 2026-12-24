-- After the click cast runs: Madoshunt has no pet again (other scenarios expect none). Dev realm
-- only; the character must be offline.
DELETE p FROM centuriondevcharacters.character_pet p JOIN centuriondevcharacters.characters c ON c.guid = p.owner
WHERE c.name = 'Madoshunt' AND c.online = 0;
DELETE s FROM centuriondevcharacters.pet_spell s WHERE s.guid = 2999999;
DELETE a FROM centuriondevcharacters.pet_aura a WHERE a.guid = 2999999;
DELETE d FROM centuriondevcharacters.pet_spell_cooldown d WHERE d.guid = 2999999;
SELECT COUNT(*) AS pets_left FROM centuriondevcharacters.character_pet p JOIN centuriondevcharacters.characters c ON c.guid = p.owner
WHERE c.name = 'Madoshunt';
