-- Madoshunt for click_cast.lua and click_cast_relog.lua: level 60, full mana, with spells to
-- bind (Hunter's Mark and Serpent Sting for an enemy, Lesser Heal for a friend, Mend Pet for the
-- pet) and a passive level 60 wolf as the current pet, so the pet frame has a unit. Dev realm
-- only. click_cast_teardown.sql takes the pet away again.
UPDATE centuriondevcharacters.characters SET level = 60, power1 = 9000, health = 9000 WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT c.guid, s.spell, 1, 0 FROM centuriondevcharacters.characters c
JOIN (SELECT 1130 AS spell UNION SELECT 1978 UNION SELECT 2050 UNION SELECT 3044 UNION SELECT 136 UNION SELECT 883) s
WHERE c.name = 'Madoshunt' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_pet (id, entry, owner, modelid, CreatedBySpell, PetType, level, exp, Reactstate,
    name, renamed, slot, curhealth, curmana, curhappiness, savetime, abdata)
SELECT 2999999, 1765, guid, 11421, 13481, 1, 60, 0, 0, 'Clicker', 1, 0, 2000, 1, 1050000, UNIX_TIMESTAMP(),
    '7 2 7 1 7 0 1 0 1 0 1 0 1 0 6 2 6 1 6 0 '
FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
SELECT name, level, online FROM centuriondevcharacters.characters WHERE name = 'Madoshunt';
SELECT id, entry, owner, slot, curhealth FROM centuriondevcharacters.character_pet WHERE id = 2999999;
