-- The people and the things of the time slip (src/server/scripts/Custom/custom_timeslip*).
-- For the world database of every realm that has it on; may be run again. Needs a restart
-- to be read (or .reload creature_template for what is there already).
-- Every model in it is the game's own, so no client needs anything.

SET @E := 927000;

DELETE FROM creature_template WHERE entry BETWEEN @E AND @E + 7;
INSERT INTO creature_template (entry, modelid1, modelid2, modelid3, name, subname, minlevel, maxlevel, faction, npcflag, speed_walk, speed_run,
    BaseAttackTime, RangeAttackTime, unit_class, unit_flags, type, AIName, MovementType, HealthModifier, flags_extra, ScriptName, VerifiedBuild) VALUES
(@E + 0, 17387, 0, 0,         'Captain Skarloc',   NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 1, 18004, 0, 0,         'Sergeant Pell',     NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 2, 18249, 0, 0,         'Tobin Hale',        NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 3, 24768, 0, 0,         'Lordaeron Footman', NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 4, 18023, 18091, 18092, 'Interned Orc',      NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 5, 18091, 0, 0,         'Forty-One',         NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL),
-- The one of today, who cannot be struck: there has been enough of that.
(@E + 6, 3662, 0, 0,          'Tobin Hale',        NULL, 20, 20, 35, 0, 1, 1.14286, 2000, 2000, 1, 768, 6, '', 0, 3, 66, 'npc_timeslip', NULL),
(@E + 7, 17999, 18000, 18001, 'Camp Guard',        NULL, 20, 20, 7, 1, 1, 1.14286, 2000, 2000, 1, 512, 7, '', 0, 3, 66, 'npc_timeslip', NULL);

DELETE FROM creature_equip_template WHERE CreatureID BETWEEN @E AND @E + 7;
INSERT INTO creature_equip_template (CreatureID, ID, ItemID1, ItemID2, ItemID3) VALUES
(@E + 0, 1, 21573, 11041, 0),
(@E + 1, 1, 5278, 1896, 0),
(@E + 2, 1, 1899, 1984, 0),
(@E + 3, 1, 12890, 1984, 0),
(@E + 6, 1, 2147, 2052, 0),
(@E + 7, 1, 4991, 0, 0);

DELETE FROM gameobject_template WHERE entry BETWEEN @E AND @E + 5;
INSERT INTO gameobject_template (entry, type, displayId, name, size) VALUES
(@E + 0, 5, 7195, 'Large Tent', 1),
(@E + 1, 5, 7194, 'Tent', 1),
(@E + 2, 5, 675, 'Cage', 1.5),
(@E + 3, 5, 7184, 'Wagon', 0.7),
(@E + 4, 5, 192,  'Campfire', 1),
(@E + 5, 5, 4715, 'Banner of Lordaeron', 1.7);
