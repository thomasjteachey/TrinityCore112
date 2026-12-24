-- Madoshunt for combat_input.lua: level 60 (as auto_shot_clip_setup.sql leaves it), full mana,
-- with Steady Shot (a cast time to hold a key on), Hunter's Mark (a harmful spell that starts no
-- attack, for mouseover casting), Lesser Heal (a heal for mouseover casting) and 800 arrows in
-- the backpack (four stacks under fixed item guids, refilled every run). Dev realm only.
UPDATE centuriondevcharacters.characters SET level = 60, power1 = 9000, health = 9000, ammoId = 2512 WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 56641, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 3044, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 1130, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 2050, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
REPLACE INTO centuriondevcharacters.item_instance (guid, itemEntry, owner_guid, count, charges, enchantments, text)
SELECT 199990000 + n.n, 2512, c.guid, 200, '0 0 0 0 0 ', '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 ', ''
FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2 UNION SELECT 3 UNION SELECT 4) n
WHERE c.name = 'Madoshunt' AND c.online = 0;
REPLACE INTO centuriondevcharacters.character_inventory (guid, bag, slot, item)
SELECT c.guid, 0, 23 + n.n, 199990000 + n.n
FROM centuriondevcharacters.characters c JOIN (SELECT 1 n UNION SELECT 2 UNION SELECT 3 UNION SELECT 4) n
WHERE c.name = 'Madoshunt' AND c.online = 0;
