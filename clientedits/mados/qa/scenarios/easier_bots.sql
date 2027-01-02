-- Before the realm starts: every high world bot is a slain nemesis, due back for Madosprobe when the rest of the scenario is over.
DELETE FROM rtstest_characters.character_bot_nemesis;
INSERT INTO rtstest_characters.character_bot_nemesis (guid, name, level, class, `rank`, epithet, zoneId, risenAt, fallen, fallenAt, returnAt, slainBy, slainByName)
  SELECT guid, name, level, class, 1, 'the Test', 1377, UNIX_TIMESTAMP() - 7200, 1, UNIX_TIMESTAMP() - 3600, UNIX_TIMESTAMP() + 450, 200098, 'Madosprobe'
  FROM rtstest_characters.characters WHERE account BETWEEN 76 AND 78 AND level >= 56;
