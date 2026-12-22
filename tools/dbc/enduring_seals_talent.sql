-- Add before END STEPS in helper.spMakeLPlusTalents. The procedure assigns
-- client talent IDs and remaps the prerequisite after this block runs.
UPDATE `dbc`.`talent_temp`
SET `ColumnIndex` = 3, `SpellRank_1` = 90220, `SpellRank_2` = 0,
    `PrereqTalent_1` = 1731, `PrereqRank_1` = 1
WHERE `ID` = 1405 AND `TabID` = 381 AND `TierID` = 3 AND `ColumnIndex` = 2 AND `SpellRank_1` = 20091;

UPDATE `dbc`.`talent_temp`
SET `ColumnIndex` = 2, `SpellRank_3` = 0, `PrereqTalent_1` = 0, `PrereqRank_1` = 0
WHERE `ID` = 1731 AND `TabID` = 381 AND `TierID` = 3 AND `ColumnIndex` = 3 AND `SpellRank_1` = 81279;
