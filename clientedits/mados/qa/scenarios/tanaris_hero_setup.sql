-- For tanaris_hero.lua on the War for Tanaris test realm (its world database): beside the Alliance's own small camp, looking at it.
DELETE FROM game_tele WHERE id = 299722;
INSERT INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (299722, -9258, -3320, 19.5, 0, 1620, 'TrtCamp');
