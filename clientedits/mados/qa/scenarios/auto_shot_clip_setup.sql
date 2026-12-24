-- Madoshunt for auto_shot_clip.lua: level 60 with Multi-Shot and Arcane Shot, full mana.
UPDATE centuriondevcharacters.characters SET level = 60, power1 = 9000, health = 9000 WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 2643, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.character_spell (guid, spell, active, disabled)
SELECT guid, 3044, 1, 0 FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
