-- Walking Sanctuary (Durli's Ghost 8 pieces) casts these copies of Consecration. They
-- are outside its rank chain and need its spell power coefficient (26573) themselves.
DELETE FROM `spell_bonus_data` WHERE `entry` BETWEEN 90532 AND 90537;
INSERT INTO `spell_bonus_data` (`entry`, `direct_bonus`, `dot_bonus`, `ap_bonus`, `ap_dot_bonus`, `comments`) VALUES
(90532, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 1 (mirrors 26573)'),
(90533, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 2 (mirrors 26573)'),
(90534, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 3 (mirrors 26573)'),
(90535, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 4 (mirrors 26573)'),
(90536, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 5 (mirrors 26573)'),
(90537, 0, 0.1191, 0, 0, 'T2 Consecration clone rank 6 (mirrors 26573)');
