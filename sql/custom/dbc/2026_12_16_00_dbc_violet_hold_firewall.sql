-- Stage the same rows in each realm's current binaries and client patches
-- with tools/dbc/violet_hold_firewall.py. Skill line 8 is the mage's Fire tab.
USE `dbc`;

DROP TEMPORARY TABLE IF EXISTS `tmp_vhr_firewall`;
CREATE TEMPORARY TABLE `tmp_vhr_firewall` LIKE `dbc`.`spell_lplus`;

INSERT INTO `tmp_vhr_firewall`
  (`ID`, `Attributes`, `Targets`, `CastingTimeIndex`, `RecoveryTime`, `ProcChance`,
   `BaseLevel`, `SpellLevel`, `DurationIndex`, `ManaCost`, `RangeIndex`, `EquippedItemClass`,
   `Effect_1`, `ImplicitTargetA_1`, `SpellVisualID_1`, `SpellIconID`,
   `Name_Lang_enUS`, `Name_Lang_Mask`, `Description_Lang_enUS`, `Description_Lang_Mask`,
   `StartRecoveryCategory`, `StartRecoveryTime`, `SpellClassSet`, `PreventionType`, `SchoolMask`)
VALUES
  (94478, 65536, 64, 1, 35000, 101,
   60, 60, 32, 200, 4, -1,
   3, 87, 33, 37,
   'Firewall', 16712190, 'Raises a 12 yd wall of flame for $d. Enemies that cross it take Fire damage and are slowed by 50% for 3 sec, once per cast.', 16712190,
   133, 1500, 3, 1, 4);

-- The wall tests line of sight at its own position. The triggered hit does
-- not need line of sight from the mage and cannot be reflected.
INSERT INTO `tmp_vhr_firewall`
  (`ID`, `AttributesEx`, `AttributesExB`, `CastingTimeIndex`, `ProcChance`,
   `BaseLevel`, `SpellLevel`, `DurationIndex`, `RangeIndex`, `EquippedItemClass`,
   `Effect_1`, `Effect_2`, `EffectDieSides_1`, `EffectBasePoints_1`, `EffectBasePoints_2`,
   `EffectMechanic_2`, `ImplicitTargetA_1`, `ImplicitTargetA_2`, `EffectAura_2`,
   `SpellVisualID_1`, `SpellIconID`, `Name_Lang_enUS`, `Name_Lang_Mask`,
   `AuraDescription_Lang_enUS`, `AuraDescription_Lang_Mask`,
   `SpellClassSet`, `DefenseType`, `SchoolMask`, `Field227`)
VALUES
  (94479, 128, 4, 1, 101,
   60, 60, 27, 13, -1,
   2, 6, 84, 374, -50,
   11, 6, 6, 33,
   143, 37, 'Firewall', 16712190,
   'Movement speed reduced by 50%.', 16712190,
   3, 1, 4, 0.243);

INSERT IGNORE INTO `dbc`.`spell_lplus` SELECT * FROM `tmp_vhr_firewall`;
INSERT IGNORE INTO `dbc`.`spell_bplus` SELECT * FROM `tmp_vhr_firewall`;
DROP TEMPORARY TABLE `tmp_vhr_firewall`;

INSERT IGNORE INTO `dbc`.`skilllineability_lplus`
  (`ID`, `SkillLine`, `Spell`, `RaceMask`, `ClassMask`, `ExcludeRace`, `ExcludeClass`, `MinSkillLineRank`,
   `SupercededBySpell`, `AcquireMethod`, `TrivialSkillLineRankHigh`, `TrivialSkillLineRankLow`, `CharacterPoints`, `NumSkillUps`)
VALUES (25178, 8, 94478, 0, 128, 0, 0, 1, 0, 0, 0, 0, 0, 0);

INSERT IGNORE INTO `dbc`.`skilllineability_bplus`
SELECT * FROM `dbc`.`skilllineability_lplus` WHERE `ID` = 25178 AND `Spell` = 94478;
