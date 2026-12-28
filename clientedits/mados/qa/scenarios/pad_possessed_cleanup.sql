-- Takes the spells pad_possessed_setup.sql gave Madoshunt away again. Dev realm only.
DELETE s FROM centuriondevcharacters.character_spell s JOIN centuriondevcharacters.characters c ON c.guid = s.guid
WHERE c.name = 'Madoshunt' AND c.online = 0 AND s.spell IN (126, 89784, 49990, 2641);
