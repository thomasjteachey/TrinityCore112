-- Madosprobe for soft_interact.lua: alive, whatever the last run did. Dev realm only.
UPDATE centuriondevcharacters.characters SET health = 9000, playerFlags = playerFlags & ~16 WHERE name = 'Madosprobe' AND online = 0;
