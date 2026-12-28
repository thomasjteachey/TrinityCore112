-- second_moon.lua: Ulduar lets nobody in below level 80. second_moon_cleanup.sql puts Madosprobe back to 60.
UPDATE centuriondevcharacters.characters SET level = 80, health = 99999, playerFlags = playerFlags & ~16 WHERE name = 'Madosprobe' AND online = 0;
