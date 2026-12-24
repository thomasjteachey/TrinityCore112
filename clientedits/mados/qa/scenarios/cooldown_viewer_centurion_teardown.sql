-- After cooldown_viewer_centurion.lua: takes back what cooldown_viewer_centurion_setup.sql taught
-- (Berserker Stance stays, cooldown_viewer_setup.sql teaches it too). Pipe to ~/wq.sh world.
USE centuriondevcharacters;
DELETE k FROM character_spell k JOIN characters c ON c.guid = k.guid
WHERE c.online = 0 AND ((c.guid = 200098 AND k.spell IN (81492, 81506, 81513, 81271, 3411, 81518, 89751))
    OR (c.guid = 200099 AND k.spell IN (90460, 81285, 81300, 81542, 23989, 81297, 90263, 19386, 81288)));
DELETE d FROM character_spell_cooldown d JOIN characters c ON c.guid = d.guid
WHERE c.guid IN (200098, 200099) AND c.online = 0;
