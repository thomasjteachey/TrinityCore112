-- For charfight_fixes.ps1: Madoshunt and Madosshape look like two of the owner's characters (a crossbow, a guild tabard)
-- and are in the dev realm's copy of that guild. Only what the character list shows is changed; ..._cleanup.sql undoes it.
CREATE TABLE IF NOT EXISTS centuriondevcharacters.qa_charfight_looks (guid INT UNSIGNED PRIMARY KEY, equipmentCache LONGTEXT, playerFlags INT UNSIGNED);
INSERT IGNORE INTO centuriondevcharacters.qa_charfight_looks SELECT guid, equipmentCache, playerFlags FROM centuriondevcharacters.characters WHERE guid IN (200099, 200290);
-- crossbow 201117 in hand
UPDATE centuriondevcharacters.characters SET playerFlags = 1792, equipmentCache = '202818 0 201226 0 202821 0 203257 0 202819 0 202827 0 202844 0 202816 0 202822 0 202817 0 202824 0 202825 0 200995 0 201345 0 202826 0 201722 0 0 0 201117 0 0 0 0 0 0 0 0 0 0 0 ' WHERE guid = 200099 AND online = 0;
-- tabard 200046, helm and cloak hidden
UPDATE centuriondevcharacters.characters SET playerFlags = 3584, equipmentCache = '202973 0 202978 0 202975 0 203262 0 202972 0 202983 0 202974 0 202976 0 202981 0 202977 0 202979 0 202967 0 200990 0 201343 0 203004 0 202205 0 202205 0 201046 0 200046 0 0 0 0 0 0 0 0 0 ' WHERE guid = 200290 AND online = 0;
INSERT IGNORE INTO centuriondevcharacters.guild_member (guildid, guid, `rank`, pnote, offnote) VALUES (1, 200099, 4, 'qa', ''), (1, 200290, 4, 'qa', '');
