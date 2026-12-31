-- The addon shrine's pets on the floor of the Gurubashi Arena, eight in each phase and on two sides of the player: for part 9 of pet_garden.lua. Only on the private test realm.
SET @n = -1;
DELETE FROM creature WHERE id BETWEEN 925800 AND 926299;
INSERT INTO creature (guid, id, map, spawnMask, phaseMask, modelid, equipment_id, position_x, position_y, position_z, orientation, spawntimesecs, curhealth)
SELECT 5925800 + n, entry, 0, 1, 2 << (n DIV 8 % 14), 0, 0, -13210.4 + 1.5 * (n % 8), IF(n < 112, 271.5, 258.5), 21.9, IF(n < 112, 4.35, 1.2), 300, 42 FROM (SELECT @n := @n + 1 n, entry FROM pet_garden_legend ORDER BY entry) l;
-- The third eight show the shrine's glows (GLOWS in pet_garden.cpp), the first of them none.
DELETE FROM creature_addon WHERE guid BETWEEN 5925800 AND 5926299;
INSERT INTO creature_addon (guid, auras) VALUES (5925817, '45457'), (5925818, '23116 26388'), (5925819, '40071'), (5925820, '22580'), (5925821, '45455'), (5925822, '45832'), (5925823, '26388');
