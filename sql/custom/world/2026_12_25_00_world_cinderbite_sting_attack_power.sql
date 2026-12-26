-- Cinderbite (T2 hunter set) burns with a Fire copy of Serpent Sting. The copy was given
-- Serpent Sting's spell power coefficient but not its 2% of ranged attack power per tick (1978).
UPDATE `spell_bonus_data` SET `ap_dot_bonus` = 0.02 WHERE `entry` = 90472 AND `ap_dot_bonus` = 0;
