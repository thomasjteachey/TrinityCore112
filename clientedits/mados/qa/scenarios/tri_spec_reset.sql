-- Before tri_spec.lua: Madosprobe (CenturionDev guid 200098, offline) back to one spec, no talents,
-- 300 gold, in front of Grezz Ragefist in Orgrimmar. Pipe to ~/wq.sh world on the game box.
USE centuriondevcharacters;
UPDATE characters SET talentGroupsCount = 1, activeTalentGroup = 0, money = 3000000,
    map = 1, zone = 1637, position_x = 1981.6, position_y = -4797.2, position_z = 56.6, orientation = 4.15
WHERE guid = 200098 AND online = 0;
DELETE FROM character_talent WHERE guid = 200098;
DELETE FROM character_action WHERE guid = 200098 AND spec > 0;
DELETE FROM character_glyphs WHERE guid = 200098 AND talentGroup > 0;
DELETE FROM character_spell WHERE guid = 200098 AND spell IN (63644, 63645, 63656);
-- The talent the scenario takes (ranks 1 and 2 of the first Arms talent) and what it brought along.
-- The server refuses a talent whose spell is still in the spellbook, so a leftover from the last
-- run would make the next one fail.
DELETE FROM character_spell WHERE guid = 200098 AND spell IN (12286, 12658, 81570);
SELECT name, level, money, talentGroupsCount, activeTalentGroup, map, online FROM characters WHERE guid = 200098;
