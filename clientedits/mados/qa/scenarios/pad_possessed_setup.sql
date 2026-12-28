-- Madoshunt for pad_possessed.lua: Eye of Kilrogg, Shadow Wraith, Iron Rune Construct (a vehicle) and Dismiss Pet, full
-- mana, no cooldowns. Dev realm only; pad_possessed_cleanup.sql takes the spells away again.
UPDATE centuriondevcharacters.characters SET level = 60, power1 = 9000, health = 9000 WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT c.guid, s.id, 1, 0 FROM centuriondevcharacters.characters c JOIN (SELECT 126 id UNION SELECT 89784 UNION SELECT 49990 UNION SELECT 2641) s
WHERE c.name = 'Madoshunt' AND c.online = 0;
DELETE d FROM centuriondevcharacters.character_spell_cooldown d JOIN centuriondevcharacters.characters c ON c.guid = d.guid
WHERE c.name = 'Madoshunt' AND c.online = 0 AND d.spell IN (126, 89784, 49990);
