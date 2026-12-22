USE `dbc`;

DROP TEMPORARY TABLE IF EXISTS `enduring_seals_spell`;
CREATE TEMPORARY TABLE `enduring_seals_spell` LIKE `spell_lplus`;
INSERT INTO `enduring_seals_spell` SELECT * FROM `spell_lplus` WHERE `ID` = 81279;
UPDATE `enduring_seals_spell` SET
    `ID` = 90220,
    `ProcChance` = 0,
    `Effect_2` = 0,
    `EffectDieSides_1` = 0,
    `EffectBasePoints_1` = 0,
    `ImplicitTargetA_2` = 0,
    `EffectAura_1` = 4,
    `EffectAura_2` = 0,
    `EffectMiscValue_1` = 0,
    `EffectSpellClassMaskA_1` = 0,
    `SpellIconID` = 2218,
    `Name_Lang_enUS` = 'Enduring Seals',
    `NameSubtext_Lang_enUS` = '',
    `Description_Lang_enUS` = 'Your seals are no longer consumed when you cast Judgement.',
    `AuraDescription_Lang_enUS` = '';

REPLACE INTO `spell_lplus` SELECT * FROM `enduring_seals_spell`;
REPLACE INTO `spell_bplus` SELECT * FROM `enduring_seals_spell`;
DROP TEMPORARY TABLE `enduring_seals_spell`;

UPDATE `spell_lplus`
SET `ProcChance` = IF(`ID` = 81279, 50, 100), `EffectBasePoints_1` = IF(`ID` = 81279, 49, 99)
WHERE `ID` IN (81279, 81280);

UPDATE `spell_bplus`
SET `ProcChance` = IF(`ID` = 81279, 50, 100), `EffectBasePoints_1` = IF(`ID` = 81279, 49, 99)
WHERE `ID` IN (81279, 81280);
