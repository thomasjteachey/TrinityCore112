-- Before cooldown_viewer_centurion.lua: Madosprobe (warrior) and Madoshunt (hunter) on CenturionDev,
-- offline, know the Centurion abilities and talents the scenario looks for, have no cooldown running
-- and the warrior logs in with full rage. Undo with cooldown_viewer_centurion_teardown.sql.
-- Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
INSERT IGNORE INTO character_spell (guid, spell, active, disabled)
SELECT c.guid, s.spell, 1, 0 FROM characters c
JOIN (SELECT 200098 AS guid, 81492 AS spell UNION SELECT 200098, 81506 UNION SELECT 200098, 81513
      UNION SELECT 200098, 81271 UNION SELECT 200098, 3411 UNION SELECT 200098, 81518 UNION SELECT 200098, 89751
      UNION SELECT 200098, 2458
      UNION SELECT 200099, 90460 UNION SELECT 200099, 81285 UNION SELECT 200099, 81300 UNION SELECT 200099, 81542
      UNION SELECT 200099, 23989 UNION SELECT 200099, 81297 UNION SELECT 200099, 90263 UNION SELECT 200099, 19386
      UNION SELECT 200099, 81288) s ON s.guid = c.guid
WHERE c.online = 0;
UPDATE characters SET power2 = 1000 WHERE guid = 200098 AND online = 0;
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid
WHERE c.guid IN (200098, 200099) AND c.online = 0;
DELETE a FROM character_aura a JOIN characters c ON c.guid = a.guid
WHERE c.guid IN (200098, 200099) AND c.online = 0 AND a.spell IN (20572, 89753);
