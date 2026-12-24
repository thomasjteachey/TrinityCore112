-- Madoshunt for damage_meter.lua: level 60, full mana, Arcane Shot and Multi-Shot, arrows (the
-- fixed item guids of combat_input_setup.sql) and the level 60 wolf of click_cast_setup.sql as the
-- current pet, whose hits the meter must credit to the hunter. Dev realm only.
UPDATE centuriondevcharacters.characters SET level = 60, power1 = 9000, health = 9000, ammoId = 2512 WHERE name = 'Madoshunt' AND online = 0;
UPDATE centuriondevcharacters.character_skills s JOIN centuriondevcharacters.characters c ON c.guid = s.guid
SET s.value = 300, s.max = 300 WHERE c.name = 'Madoshunt' AND c.online = 0 AND s.skill = 45; -- bows: at 1 every shot misses
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT c.guid, s.spell, 1, 0 FROM centuriondevcharacters.characters c
JOIN (SELECT 2643 AS spell UNION SELECT 3044 UNION SELECT 136 UNION SELECT 883) s
WHERE c.name = 'Madoshunt' AND c.online = 0;
REPLACE INTO centuriondevcharacters.item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990000 + n.n, 2512, c.guid, 200, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2 UNION SELECT 3 UNION SELECT 4) n
WHERE c.name = 'Madoshunt' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 23 + n.n, 199990000 + n.n
FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2 UNION SELECT 3 UNION SELECT 4) n
WHERE c.name = 'Madoshunt' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_pet (id, entry, owner, modelid, CreatedBySpell, PetType, level, exp, Reactstate,
    name, renamed, slot, curhealth, curmana, curhappiness, savetime, abdata)
SELECT 2999999, 1765, guid, 11421, 13481, 1, 60, 0, 0, 'Clicker', 1, 0, 2000, 1, 1050000, UNIX_TIMESTAMP(),
    '7 2 7 1 7 0 1 0 1 0 1 0 1 0 6 2 6 1 6 0 '
FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
