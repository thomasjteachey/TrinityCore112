-- Apply with the tournament poison grants in eternity_code_extra.sql while
-- Eternity is stopped. Startrogue supplies the action bar for new rogues.
-- Keep each existing slot and spec, including customized layouts.
USE eternitycharacters;
UPDATE character_action AS a
JOIN characters AS c ON c.guid = a.guid
SET a.action = 25351
WHERE c.class = 4 AND (c.extra_flags & 4096) <> 0
  AND a.type = 0 AND a.action = 11356;
