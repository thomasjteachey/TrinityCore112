UPDATE centuriondevcharacters.characters c JOIN centuriondevcharacters.qa_charfight_looks q ON q.guid = c.guid SET c.equipmentCache = q.equipmentCache, c.playerFlags = q.playerFlags WHERE c.online = 0;
DELETE FROM centuriondevcharacters.guild_member WHERE guid IN (200099, 200290) AND guildid = 1 AND pnote = 'qa';
DROP TABLE IF EXISTS centuriondevcharacters.qa_charfight_looks;
