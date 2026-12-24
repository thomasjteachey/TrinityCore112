-- Elemental Focus: 10% after any Fire, Frost or Nature damage spell, as its tooltip
-- says. The stock row only let critical strikes roll for it.
UPDATE `spell_proc` SET `HitMask` = 0 WHERE `SpellId` = 16164;
