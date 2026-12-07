INSERT IGNORE INTO `spell_ranks` (`first_spell_id`, `spell_id`, `rank`) VALUES
(81542, 81542, 1),
(81542, 81543, 2),
(81542, 81544, 3),
(81542, 81545, 4);

INSERT IGNORE INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(-81542, 'spell_hun_sniper_shot');

INSERT INTO `spell_custom_attr` (`entry`, `attributes`) VALUES
(81542, 0x08000000),
(81543, 0x08000000),
(81544, 0x08000000),
(81545, 0x08000000)
ON DUPLICATE KEY UPDATE `attributes` = `attributes` | 0x08000000;

-- Realms using the class trainer list offer the higher ranks at Aimed Shot's prices.
INSERT IGNORE INTO `trainer_spell`
(`TrainerId`, `SpellId`, `MoneyCost`, `ReqSkillLine`, `ReqSkillRank`, `ReqAbility1`, `ReqAbility2`, `ReqAbility3`, `ReqLevel`)
SELECT `TrainerId`, ranks.spell, `MoneyCost`, `ReqSkillLine`, `ReqSkillRank`, ranks.previous, 0, 0, `ReqLevel`
FROM `trainer_spell`
JOIN (
    SELECT 20902 AS donor, 81543 AS spell, 81542 AS previous
    UNION ALL SELECT 20903, 81544, 81543
    UNION ALL SELECT 20904, 81545, 81544
) AS ranks ON `SpellId` = ranks.donor;
