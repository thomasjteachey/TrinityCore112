-- Illumination: Holy Shock's heal has another family bit in this Spell.dbc.
UPDATE `spell_proc` SET `SpellFamilyMask0` = `SpellFamilyMask0` | 0x200000 WHERE `SpellId` = -20210;
