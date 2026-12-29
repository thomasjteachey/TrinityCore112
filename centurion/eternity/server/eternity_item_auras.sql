-- Eternity world only. Apply after the item scripts import, before server startup.
-- The base spell already grants the unconditional amount. Its equipped
-- companion supplies the additional amount once inside Forever's area group.
START TRANSACTION;

INSERT IGNORE INTO eternity_area_group (area_group, area) VALUES
    (8217, 10), (9071, 12), (9071, 40), (9071, 44), (9071, 1581),
    (9073, 85), (9073, 130), (9073, 209), (9081, 17), (9081, 400),
    (9081, 491), (9081, 722), (9227, 130), (9227, 267), (9253, 616),
    (9253, 16597), (9337, 2177), (9337, 3217), (9338, 8), (9338, 15);

-- Native Worgen displays. Keep existing classifications.
INSERT INTO eternity_display_kind (display, kinds) VALUES
    (202, 2097152), (203, 2097152), (522, 2097152), (523, 2097152), (524, 2097152),
    (563, 2097152), (564, 2097152), (574, 2097152), (657, 2097152), (729, 2097152),
    (736, 2097152), (1098, 2097152), (1947, 2097152), (1979, 2097152), (11179, 2097152),
    (11180, 2097152), (11181, 2097152), (17053, 2097152), (19044, 2097152), (22244, 2097152),
    (23838, 2097152), (23839, 2097152), (23996, 2097152), (26269, 2097152), (26314, 2097152),
    (26315, 2097152), (26327, 2097152), (26787, 2097152), (26788, 2097152), (26789, 2097152),
    (26790, 2097152), (26791, 2097152), (26792, 2097152), (26793, 2097152), (26794, 2097152),
    (26795, 2097152), (26796, 2097152), (26797, 2097152), (28051, 2097152)
ON DUPLICATE KEY UPDATE kinds = kinds | 2097152;

-- Native Qiraji and Silithid displays. Keep existing classifications.
INSERT INTO eternity_display_kind (display, kinds) VALUES
    (91, 4194304), (92, 4194304), (157, 4194304), (481, 4194304), (482, 4194304),
    (1062, 4194304), (1063, 4194304), (1064, 4194304), (1561, 4194304), (2303, 4194304),
    (2592, 4194304), (3194, 4194304), (3195, 4194304), (5297, 4194304), (6633, 4194304),
    (7350, 4194304), (7469, 4194304), (7470, 4194304), (7511, 4194304), (7619, 4194304),
    (8971, 4194304), (9028, 4194304), (9029, 4194304), (9229, 4194304), (9354, 4194304),
    (9469, 4194304), (10031, 4194304), (11079, 4194304), (11084, 4194304), (11085, 4194304),
    (11086, 4194304), (11087, 4194304), (11088, 4194304), (11089, 4194304), (11090, 4194304),
    (11091, 4194304), (11092, 4194304), (11093, 4194304), (11094, 4194304), (11095, 4194304),
    (11096, 4194304), (11097, 4194304), (11099, 4194304), (11104, 4194304), (11105, 4194304),
    (11106, 4194304), (11107, 4194304), (11108, 4194304), (11142, 4194304), (11143, 4194304),
    (11144, 4194304), (12149, 4194304), (12150, 4194304), (12151, 4194304), (12152, 4194304),
    (12153, 4194304), (12154, 4194304), (12155, 4194304), (12156, 4194304), (12157, 4194304),
    (12158, 4194304), (12159, 4194304), (12160, 4194304), (13095, 4194304), (13096, 4194304),
    (14521, 4194304), (14522, 4194304), (14985, 4194304), (15272, 4194304), (15273, 4194304),
    (15274, 4194304), (15333, 4194304), (15334, 4194304), (15335, 4194304), (15337, 4194304),
    (15338, 4194304), (15339, 4194304), (15340, 4194304), (15344, 4194304), (15345, 4194304),
    (15354, 4194304), (15355, 4194304), (15356, 4194304), (15357, 4194304), (15360, 4194304),
    (15362, 4194304), (15376, 4194304), (15378, 4194304), (15417, 4194304), (15431, 4194304),
    (15434, 4194304), (15437, 4194304), (15439, 4194304), (15452, 4194304), (15464, 4194304),
    (15465, 4194304), (15467, 4194304), (15468, 4194304), (15483, 4194304), (15487, 4194304),
    (15488, 4194304), (15489, 4194304), (15490, 4194304), (15491, 4194304), (15492, 4194304),
    (15493, 4194304), (15494, 4194304), (15495, 4194304), (15496, 4194304), (15497, 4194304),
    (15498, 4194304), (15545, 4194304), (15546, 4194304), (15576, 4194304), (15583, 4194304),
    (15654, 4194304), (15655, 4194304), (15656, 4194304), (15657, 4194304), (15658, 4194304),
    (15682, 4194304), (15693, 4194304), (15694, 4194304), (15695, 4194304), (15697, 4194304),
    (15699, 4194304), (15703, 4194304), (15705, 4194304), (15709, 4194304), (15738, 4194304),
    (15739, 4194304), (15740, 4194304), (15741, 4194304), (15742, 4194304), (15743, 4194304),
    (15761, 4194304), (15778, 4194304), (15785, 4194304), (15794, 4194304), (15929, 4194304),
    (17270, 4194304), (17655, 4194304), (18410, 4194304), (18411, 4194304), (19067, 4194304),
    (19897, 4194304), (19898, 4194304), (19943, 4194304), (22432, 4194304), (22641, 4194304),
    (23207, 4194304), (23259, 4194304), (23298, 4194304), (23300, 4194304), (23302, 4194304),
    (25089, 4194304), (25090, 4194304), (25091, 4194304), (25093, 4194304), (25126, 4194304),
    (25127, 4194304), (25724, 4194304), (25856, 4194304), (25857, 4194304), (25858, 4194304),
    (25859, 4194304), (25860, 4194304), (26359, 4194304), (29113, 4194304), (29541, 4194304),
    (29594, 4194304), (29595, 4194304), (29596, 4194304), (29597, 4194304), (117132, 4194304)
ON DUPLICATE KEY UPDATE kinds = kinds | 4194304;

-- Remove the old multipliers only for the seven base spells whose
-- additional amounts are already on the same items as separate spells.
DELETE FROM eternity_aura_while WHERE mode = 1 AND `condition` = 3 AND aura_spell IN
    (1287561, 1287704, 1292011, 1292121, 1292575, 1293199, 1294646, 1306076, 1306632, 1306672, 1306908, 1307199, 1308022, 1308351, 1308352, 1308511, 1308516, 1308520, 1308531, 1308764, 1308769, 1308770, 1309369, 1311895, 1315971, 1315990, 1316052, 1316054, 1316056, 1316058, 1317285, 1317442, 1317444, 1317486, 1317999, 1318002, 1318003, 1318103, 1318125, 1318130, 1318132, 1318318, 1318326, 1318327, 1318328, 1320330, 1320332);
DELETE FROM spell_script_names WHERE ScriptName = 'spell_ety_item_aura_while' AND spell_id IN
    (1287561, 1308351, 1308516, 1308769, 1318326, 1318328, 1320330);

-- Buff holds the out-of-area value (zero). Amount is signed, including
-- damage taken and spell penetration. Each effect has its own row.
INSERT INTO eternity_aura_while (aura_spell, mode, buff, effect, amount, `condition`, arg) VALUES
    (1287704, 1, 0, 0, 28, 3, 9161),
    (1287704, 1, 0, 1, 28, 3, 9161),
    (1292011, 1, 0, 0, 2, 3, 9071),
    (1292121, 1, 0, 0, 2, 3, 9073),
    (1292575, 1, 0, 0, 2, 3, 8217),
    (1293199, 1, 0, 0, 3, 3, 9081),
    (1294646, 1, 0, 0, 7, 3, 9097),
    (1306076, 1, 0, 0, 5, 3, 9161),
    (1306632, 1, 0, 0, 10, 3, 9163),
    (1306672, 1, 0, 0, 30, 3, 9162),
    (1306908, 1, 0, 0, 3, 3, 9164),
    (1307199, 1, 0, 0, 12, 3, 9202),
    (1307199, 1, 0, 1, 12, 3, 9202),
    (1308022, 1, 0, 0, 5, 3, 9161),
    (1308352, 1, 0, 0, 21, 3, 9164),
    (1308352, 1, 0, 1, 21, 3, 9164),
    (1308511, 1, 0, 0, 1, 3, 9164),
    (1308520, 1, 0, 0, 2, 3, 9161),
    (1308531, 1, 0, 0, 4, 3, 9161),
    (1308764, 1, 0, 0, 6, 3, 9165),
    (1308770, 1, 0, 0, 5, 3, 9165),
    (1309369, 1, 0, 0, 2, 3, 9227),
    (1311895, 1, 0, 0, 4, 3, 9253),
    (1315971, 1, 0, 0, -4, 3, 9161),
    (1315990, 1, 0, 0, 4, 3, 9161),
    (1316052, 1, 0, 0, 5, 3, 9161),
    (1316054, 1, 0, 0, 6, 3, 9161),
    (1316056, 1, 0, 0, 6, 3, 9161),
    (1316058, 1, 0, 0, 5, 3, 9161),
    (1317285, 1, 0, 0, -5, 3, 9337),
    (1317442, 1, 0, 0, 7, 3, 9161),
    (1317444, 1, 0, 0, -7, 3, 9161),
    (1317486, 1, 0, 0, 3, 3, 9338),
    (1317999, 1, 0, 0, 28, 3, 9161),
    (1317999, 1, 0, 1, 28, 3, 9161),
    (1318002, 1, 0, 0, 16, 3, 9161),
    (1318002, 1, 0, 1, 16, 3, 9161),
    (1318003, 1, 0, 0, 16, 3, 9161),
    (1318003, 1, 0, 1, 16, 3, 9161),
    (1318103, 1, 0, 0, 8, 3, 9161),
    (1318125, 1, 0, 0, 10, 3, 9161),
    (1318130, 1, 0, 0, 8, 3, 9161),
    (1318132, 1, 0, 0, 10, 3, 9161),
    (1318318, 1, 0, 0, -6, 3, 9337),
    (1318327, 1, 0, 0, 15, 3, 9162),
    (1318327, 1, 0, 1, 15, 3, 9162),
    (1320332, 1, 0, 0, 11, 3, 9326),
    (1320332, 1, 0, 1, 4, 3, 9326);

-- Only humanoids, beasts and dragonkin can receive Seed of Renewal.
INSERT IGNORE INTO eternity_spell_versus
    (spell, multiplier, type_mask, kind_mask, `condition`, arg, extra_spell, extra_always, nearest_ally)
VALUES (443278, 1, 67, 0, 0, 0, 0, 0, 0);

-- Forever summon 443631 uses entry 221104. Use the existing Wild Flower
-- display, untargetable and immune to players and NPCs, without a spawn.
INSERT IGNORE INTO creature_template
    (entry, modelid1, name, faction, unit_class, unit_flags, type, BaseAttackTime, RangeAttackTime)
VALUES (221104, 24890, 'Healing Blossom', 35, 1, 33555200, 10, 2000, 2000);

INSERT IGNORE INTO spell_script_names (spell_id, ScriptName) VALUES
    (1250889, 'spell_ety_item_predatory_senses'),
    (443278, 'spell_ety_item_versus_only'),
    (443678, 'spell_ety_item_seed_of_renewal'),
    (1249118, 'spell_ety_item_combat_heal'),
    (1294064, 'spell_ety_item_combat_heal'),
    (370391, 'spell_ety_item_failsafe_phylactery'),
    (1287704, 'spell_ety_item_aura_while'),
    (1291097, 'spell_ety_item_damage_sigmoid'),
    (1292011, 'spell_ety_item_aura_while'),
    (1292121, 'spell_ety_item_aura_while'),
    (1292252, 'spell_ety_item_creature_target'),
    (1292575, 'spell_ety_item_aura_while'),
    (1293199, 'spell_ety_item_aura_while'),
    (1293306, 'spell_ety_item_grim_fetish'),
    (1294617, 'spell_ety_item_theka'),
    (1294646, 'spell_ety_item_aura_while'),
    (1296664, 'spell_ety_item_creature_target'),
    (1302874, 'spell_ety_item_mysticbloom'),
    (1306076, 'spell_ety_item_aura_while'),
    (1306632, 'spell_ety_item_aura_while'),
    (1306672, 'spell_ety_item_aura_while'),
    (1306908, 'spell_ety_item_aura_while'),
    (1307199, 'spell_ety_item_aura_while'),
    (1308022, 'spell_ety_item_aura_while'),
    (1308352, 'spell_ety_item_aura_while'),
    (1308511, 'spell_ety_item_aura_while'),
    (1308520, 'spell_ety_item_aura_while'),
    (1308531, 'spell_ety_item_aura_while'),
    (1308764, 'spell_ety_item_aura_while'),
    (1308770, 'spell_ety_item_aura_while'),
    (1309369, 'spell_ety_item_aura_while'),
    (1311895, 'spell_ety_item_aura_while'),
    (1314412, 'spell_ety_item_renewing_flame'),
    (1315878, 'spell_ety_item_flamebreak'),
    (1315971, 'spell_ety_item_aura_while'),
    (1315990, 'spell_ety_item_aura_while'),
    (1316052, 'spell_ety_item_aura_while'),
    (1316054, 'spell_ety_item_aura_while'),
    (1316056, 'spell_ety_item_aura_while'),
    (1316058, 'spell_ety_item_aura_while'),
    (1317285, 'spell_ety_item_aura_while'),
    (1317442, 'spell_ety_item_aura_while'),
    (1317444, 'spell_ety_item_aura_while'),
    (1317486, 'spell_ety_item_aura_while'),
    (1317999, 'spell_ety_item_aura_while'),
    (1318002, 'spell_ety_item_aura_while'),
    (1318003, 'spell_ety_item_aura_while'),
    (1318103, 'spell_ety_item_aura_while'),
    (1318125, 'spell_ety_item_aura_while'),
    (1318130, 'spell_ety_item_aura_while'),
    (1318132, 'spell_ety_item_aura_while'),
    (1318318, 'spell_ety_item_aura_while'),
    (1318327, 'spell_ety_item_aura_while'),
    (1320332, 'spell_ety_item_aura_while');

-- The cleansing effects and Rock Sentinel require heals, not any positive cast.
UPDATE spell_proc SET SpellTypeMask = 2 WHERE SpellId IN (1294064, 1297370, 1308911);

-- Libram of Holy Alacrity listens for the Holy Shock cast, including its
-- hostile version. The buff's own spell modifier selects the next Holy Light.
-- The one-charge buff has no DBC proc flags. Consume it on a completed
-- positive magic cast only if its cast-time modifier was actually applied.
INSERT IGNORE INTO spell_proc
    (SpellId, SpellFamilyName, SpellFamilyMask2, ProcFlags, SpellPhaseMask, AttributesMask, Charges) VALUES
    (449982, 10, 1024, 16384, 1, 8, 1);

-- Debt Collection requires a full resist. The two combat-entry buffs spend
-- their charge only on physical damage.
INSERT IGNORE INTO spell_proc
    (SpellId, SchoolMask, SpellFamilyName, SpellFamilyMask0, ProcFlags, SpellTypeMask, SpellPhaseMask, HitMask, Charges) VALUES
    (449980,  0, 10, 2097152, 87040,   0, 1, 0, 0),
    (1292594, 0,  0,       0,     0,   0, 2, 8, 0),
    (1291908, 1,  0,       0, 1048576, 0, 0, 0, 1),
    (1298231, 1,  0,       0, 1048576, 0, 0, 0, 1);

COMMIT;
