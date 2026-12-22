-- Run at cutover with worldserver stopped and its new DBCs ready.
-- A spec with Improved Retribution Aura or partial Sanctified Seals is reset.
-- An otherwise eligible 3/3 spec keeps all three points in the new layout.
DROP TEMPORARY TABLE IF EXISTS `enduring_seals_specs`;
CREATE TEMPORARY TABLE `enduring_seals_specs` (
    `guid` INT UNSIGNED NOT NULL,
    `talentGroup` TINYINT UNSIGNED NOT NULL,
    `active_spec` BOOLEAN NOT NULL,
    `reset_spec` BOOLEAN NOT NULL,
    PRIMARY KEY (`guid`, `talentGroup`)
) ENGINE=InnoDB;

START TRANSACTION;

-- After cutover, Sanctified Seals ranks without Enduring Seals are valid.
-- Record the cutover atomically so a retry cannot reset a new build.
INSERT IGNORE INTO `updates` (`name`) VALUES ('2026_12_22_00_characters_enduring_seals.sql');
SET @migrate_legacy_seals = ROW_COUNT() = 1;

INSERT INTO `enduring_seals_specs` (`guid`, `talentGroup`, `active_spec`, `reset_spec`)
SELECT t.`guid`, t.`talentGroup`, t.`talentGroup` = c.`activeTalentGroup`,
       MAX(t.`spell` IN (20091, 20092)) OR NOT MAX(t.`spell` = 81281)
FROM `character_talent` t
JOIN `characters` c ON c.`guid` = t.`guid` AND c.`class` = 2
WHERE @migrate_legacy_seals AND t.`spell` IN (20091, 20092, 81279, 81280, 81281)
GROUP BY t.`guid`, t.`talentGroup`, c.`activeTalentGroup`;

-- ResetTalents at login handles the rest of the active build and any spells
-- taught by its other talents. Inactive builds have no spells to unlearn.
UPDATE `characters` c
JOIN `enduring_seals_specs` s ON s.`guid` = c.`guid` AND s.`active_spec` AND s.`reset_spec`
SET c.`at_login` = c.`at_login` | 4;

DELETE t FROM `character_talent` t
JOIN `enduring_seals_specs` s ON s.`guid` = t.`guid` AND s.`talentGroup` = t.`talentGroup`
WHERE (s.`reset_spec` AND NOT s.`active_spec`) OR t.`spell` IN (20091, 20092, 81279, 81280, 81281, 90220);

INSERT INTO `character_talent` (`guid`, `spell`, `talentGroup`)
SELECT s.`guid`, spells.`spell`, s.`talentGroup`
FROM `enduring_seals_specs` s
CROSS JOIN (SELECT 81280 AS `spell` UNION ALL SELECT 90220) spells
WHERE NOT s.`reset_spec`;

-- The active spec is loaded from the spellbook as well as the talent map.
-- Drop old passives, then let the replacement passives apply from fresh spells.
DELETE p FROM `character_spell` p
JOIN `characters` c ON c.`guid` = p.`guid` AND c.`class` = 2
LEFT JOIN `enduring_seals_specs` s ON s.`guid` = p.`guid` AND s.`active_spec`
WHERE @migrate_legacy_seals AND (p.`spell` IN (20091, 20092, 81281)
   OR (s.`guid` IS NOT NULL AND p.`spell` IN (81279, 81280, 90220)));

DELETE a FROM `character_aura` a
JOIN `characters` c ON c.`guid` = a.`guid` AND c.`class` = 2
LEFT JOIN `enduring_seals_specs` s ON s.`guid` = a.`guid` AND s.`active_spec`
WHERE @migrate_legacy_seals AND (a.`spell` IN (20091, 20092, 81281)
   OR (s.`guid` IS NOT NULL AND a.`spell` IN (81279, 81280, 90220)));

INSERT INTO `character_spell` (`guid`, `spell`, `active`, `disabled`)
SELECT s.`guid`, spells.`spell`, 1, 0
FROM `enduring_seals_specs` s
CROSS JOIN (SELECT 81280 AS `spell` UNION ALL SELECT 90220) spells
WHERE s.`active_spec` AND NOT s.`reset_spec`;

COMMIT;
DROP TEMPORARY TABLE `enduring_seals_specs`;
