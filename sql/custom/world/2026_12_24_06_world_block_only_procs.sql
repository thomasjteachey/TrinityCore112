-- Shield Specialization and Greater Blessing of Sanctuary: their texts here say block,
-- the stock rows also answer to dodge and parry.
UPDATE `spell_proc` SET `HitMask` = 64 WHERE `SpellId` IN (-12298, 25899);
