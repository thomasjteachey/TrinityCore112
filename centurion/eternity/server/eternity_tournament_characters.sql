-- One-time backfill after applying eternity_tournament.conf to Eternity.
-- Online characters get the grant through ApplyCharacterKit at login.
-- PLAYER_EXTRA_TOURNAMENT_MODE is 0x1000. Queue opt-in alone does not qualify.
USE eternitycharacters;
INSERT INTO character_spell (guid, spell, active, disabled)
SELECT c.guid, 91001, 1, 0 FROM characters c
WHERE (c.extra_flags & 4096) <> 0 AND c.deleteDate IS NULL AND c.online = 0
ON DUPLICATE KEY UPDATE active = 1, disabled = 0;
