-- Flicks Reelspinner, who puts the videos on (scripts/Custom/custom_arena_screen.cpp), beside the arena master and in his
-- phases, and in the common one with the Warchief, where the test characters are. For the test realm by rts-qa.ps1 -Sql; a realm that gets the screen needs these rows too. Safe to run again.
DELETE FROM creature WHERE id = 925710;
DELETE FROM creature_template WHERE entry = 925710;
INSERT INTO creature_template (entry, modelid1, name, subname, gossip_menu_id, minlevel, maxlevel, exp, faction, npcflag, speed_walk, speed_run, scale,
    BaseAttackTime, RangeAttackTime, unit_class, unit_flags, unit_flags2, type, HealthModifier, ManaModifier, ArmorModifier, DamageModifier,
    RegenHealth, flags_extra, ScriptName, VerifiedBuild)
VALUES (925710, 7168, 'Flicks Reelspinner', 'Arena Screen', 0, 60, 60, 0, 35, 1, 1, 1.14286, 1,
    2000, 2000, 1, 768, 2048, 7, 1, 1, 1, 1, 1, 2, 'npc_arena_screen', 12340);
INSERT INTO creature (guid, id, map, phaseMask, position_x, position_y, position_z, orientation, spawntimesecs, curhealth, MovementType)
VALUES (925710, 925710, 0, 327681, -13216.6, 232.4, 33.45, 4.35, 30, 1, 0);
-- The sand below the side that faces the Warchief, for arena_motion_drive.sh.
REPLACE INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (999001, -13212, 256, 22.6, 1.13, 0, 'ScreenRing');
