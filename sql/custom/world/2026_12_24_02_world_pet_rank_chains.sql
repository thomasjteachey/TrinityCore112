-- Pet Charge rank 4 was missing from its rank chain and Lightning Breath rank 1
-- stood alone, so a pet could hold them next to another rank of the same ability.
DELETE FROM `spell_ranks` WHERE `first_spell_id` IN (7371, 24844, 25008);
INSERT INTO `spell_ranks` (`first_spell_id`, `spell_id`, `rank`) VALUES
(7371, 7371, 1), (7371, 26177, 2), (7371, 26178, 3), (7371, 26179, 4), (7371, 26201, 5), (7371, 27685, 6),
(24844, 24844, 1), (24844, 25008, 2), (24844, 25009, 3), (24844, 25010, 4), (24844, 25011, 5), (24844, 25012, 6);
