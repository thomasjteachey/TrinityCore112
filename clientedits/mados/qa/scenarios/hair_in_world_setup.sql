-- Madosshape as a troll woman with long braids for hair_in_world.lua; hair_in_world_cleanup.sql makes her the orc again.
UPDATE centuriondevcharacters.characters SET race = 8, gender = 1, skin = 0, face = 0, facialStyle = 0, hairStyle = 4, hairColor = 2 WHERE name = 'Madosshape' AND race = 2 AND online = 0;
