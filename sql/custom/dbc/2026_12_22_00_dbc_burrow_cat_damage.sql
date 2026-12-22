-- The Cat Form penalty aura (81810) exists in Centurion's Spell.dbc only.
-- Keep the talent description in the legacy SQL mirrors in sync with it.
UPDATE `spell_lplus`
SET `Description_Lang_enUS` = REPLACE(`Description_Lang_enUS`, '25% less damage in Cat Form', '10% less damage in Cat Form')
WHERE `ID` = 81804 AND `Name_Lang_enUS` = 'Burrow';

UPDATE `spell_bplus`
SET `Description_Lang_enUS` = REPLACE(`Description_Lang_enUS`, '25% less damage in Cat Form', '10% less damage in Cat Form')
WHERE `ID` = 81804 AND `Name_Lang_enUS` = 'Burrow';
