-- Eternity only. Run after the class and item imports, before worldserver startup.
-- ForeverCore 54d0dfb7a9, classic_aura_exclusivity and the camp, Well Fed,
-- consumable and judgement updates. See eternity_aura_stacking_checks.md.
USE eternityworld;
START TRANSACTION;

-- Disable conflicting inherited rules only. Group definitions may still be
-- used elsewhere. Lower group IDs win even when a later rule is more specific.
-- Group 1010 moves to SpellSpecific so it cannot hide stronger blessing ranks.
-- Group 2900 remains one Bane per warlock, independently of curses.
DELETE FROM spell_group_stack_rules WHERE (group_id, stack_rule) IN (
    (1002,4), (1003,4), (1004,4), (1005,4), (1006,1), (1008,1), (1010,2), (1011,2),
    (1015,3), (1019,3), (1022,4), (1023,4), (1025,3), (1029,1), (1037,3), (1038,3),
    (1051,3), (1054,3), (1056,3), (1058,3), (1059,3), (1061,4), (1062,4), (1086,4),
    (1087,4), (1088,4), (1089,4), (1090,4), (1093,4), (1095,4), (1096,4), (1097,1),
    (1100,1), (1104,1), (1105,3), (1107,4), (1123,1), (1124,3), (1125,3), (1131,4),
    (1144,4), (1159,4), (1160,4), (1167,4), (1169,4), (1172,4), (1173,4), (1177,4),
    (1179,4), (1181,4), (1188,4), (1229,4), (1243,4), (1244,1), (1246,1), (1247,4),
    (1248,4), (50002,1));

-- Classic elixirs coexist. Natural flasks belong only in the one-flask group.
-- 11406 also stays out if the stock item conversion has already removed it.
DELETE FROM spell_group WHERE id = 1 AND spell_id IN (
    2367, 2374, 3160, 3164, 7844, 8212, 10667, 10669, 11328, 11334,
    11390, 11405, 11406, 11474, 16322, 16323, 16329, 17038, 17537, 17538,
    17539, 21920, 26276, 1293740, 1293741, 1293742, 1293743);
DELETE FROM spell_group WHERE id = 2 AND spell_id IN (
    673, 2378, 2380, 3166, 3219, 3220, 3222, 3223, 3593, 10668,
    10692, 10693, 11319, 11348, 11349, 11371, 11396, 15231, 15233, 16321,
    16325, 16326, 16327, 17535, 24361, 24363, 24382, 24383, 24417, 27652,
    27653, 1293740, 1293741, 1293742, 1293743);

-- First ranks only. SpellMgr rejects later ranks and expands chains at lookup.
-- Keep the seven existing camp groups (1400900-1400906), already identical.
DELETE FROM spell_group WHERE id BETWEEN 1400100 AND 1400226
    OR id BETWEEN 1400920 AND 1400926 OR id IN (1400930,1400931,1500,1501);
DELETE FROM spell_group_stack_rules WHERE group_id BETWEEN 1400100 AND 1400226
    OR group_id BETWEEN 1400920 AND 1400926 OR group_id IN (1400930,1400931,1500,1501);
DELETE FROM spell_group WHERE id = 1001 AND spell_id IN (18191,18192,18194,18222,22730,25661);

INSERT INTO spell_group (id, spell_id) VALUES
    (1001,18191), (1001,18192), (1001,18194), (1001,18222), (1001,22730), (1001,25661), -- Well Fed
    (1500,3408), (1500,5761), -- Crippling Poison / Mind-numbing Poison
    (1501,2823), (1501,8679), -- Deadly Poison / Instant Poison
    (1400100,17), -- Power Word: Shield
    (1400101,116), -- Frostbolt
    (1400102,118), -- Polymorph
    (1400103,120), -- Cone of Cold
    (1400104,122), -- Frost Nova
    (1400105,168), -- Frost Armor
    (1400106,324), -- Lightning Shield
    (1400107,453), -- Mind Soothe
    (1400108,467), -- Thorns
    (1400109,498), -- Divine Protection
    (1400110,543), -- Fire Ward
    (1400111,586), -- Fade
    (1400112,588), -- Inner Fire
    (1400113,604), -- Dampen Magic
    (1400114,605), -- Mind Control
    (1400115,642), -- Divine Shield
    (1400116,687), -- Demon Skin
    (1400117,702), -- Curse of Weakness
    (1400118,704), -- Curse of Recklessness
    (1400119,706), -- Demon Armor
    (1400120,710), -- Banish
    (1400121,770), -- Faerie Fire
    (1400122,853), -- Hammer of Justice
    (1400123,976), -- Shadow Protection
    (1400124,1008), -- Amplify Magic
    (1400125,1022), -- Blessing of Protection
    (1400126,1098), -- Subjugate Demon
    (1400127,1126), -- Mark of the Wild
    (1400128,1130), -- Hunter's Mark
    (1400129,1243), -- Power Word: Fortitude
    (1400130,1459), -- Arcane Intellect
    (1400131,1463), -- Mana Shield
    (1400132,1513), -- Scare Beast
    (1400133,1714), -- Curse of Tongues
    (1400134,2096), -- Mind Vision
    (1400135,2637), -- Hibernate
    (1400136,2652), -- Touch of Weakness
    (1400137,2878), -- Turn Undead
    (1400138,2908), -- Soothe Animal
    (1400139,2974), -- Wing Clip
    (1400140,5484), -- Howl of Terror
    (1400141,5782), -- Fear
    (1400142,6117), -- Mage Armor
    (1400143,6143), -- Frost Ward
    (1400144,6229), -- Shadow Ward
    (1400145,6789), -- Death Coil
    (1400146,6940), -- Blessing of Sacrifice
    (1400147,7302), -- Ice Armor
    (1400148,8034), (1400148,8037), (1400148,10458), (1400148,16352), (1400148,16353), -- Frostbrand Attack
    (1400149,8056), -- Frost Shock
    (1400150,8122), -- Psychic Scream
    (1400151,9035), -- Hex of Weakness
    (1400152,9484), -- Shackle Undead
    (1400153,11113), -- Blast Wave
    (1400154,11426), -- Ice Barrier
    (1400155,13165), -- Aspect of the Hawk
    (1400156,13218), (1400156,13222), (1400156,13223), (1400156,13224), -- Wound Poison
    (1400157,13896), -- Feedback
    (1400158,14752), (1400158,27681), -- Divine Spirit / Prayer of Spirit
    (1400159,16689), -- Nature's Grasp
    (1400160,17877), -- Shadowburn
    (1400161,18137), -- Shadowguard
    (1400162,19306), -- Counterattack
    (1400163,1299346), -- Trueshot Aura
    (1400164,19740), -- Blessing of Might
    (1400165,19742), -- Blessing of Wisdom
    (1400166,19977), (1400166,19978), (1400166,19979), -- Blessing of Light
    (1400167,20043), -- Aspect of the Wild
    (1400168,20165), -- Seal of Light
    (1400169,20166), -- Seal of Wisdom
    (1400170,20375), -- Seal of Command
    (1400171,20925), -- Holy Shield
    (1400172,21082), -- Seal of the Crusader
    (1400173,20154), -- Seal of Righteousness
    (1400174,21562), -- Prayer of Fortitude
    (1400175,21849), -- Gift of the Wild
    (1400176,25782), -- Greater Blessing of Might
    (1400177,25894), -- Greater Blessing of Wisdom
    (1400178,19740), (1400178,25782), -- Blessing of Might / Greater Blessing of Might
    (1400179,24382), (1400179,24383), (1400179,24417), -- Spirit of Zanza / Swiftness of Zanza / Sheen of Zanza
    (1400180,10668), (1400180,10671), (1400180,10691), (1400180,10693), (1400180,24382), -- Spirit of Boar / Spiritual Domination / Spirit of Zanza
    (1400181,19742), (1400181,25894), -- Blessing of Wisdom / Greater Blessing of Wisdom
    (1400182,20217), (1400182,25898), -- Blessing of Kings / Greater Blessing of Kings
    (1400183,10667), (1400183,10668), (1400183,10669), (1400183,10670), (1400183,10671),
    (1400183,10672), (1400183,10690), (1400183,10691), (1400183,10692), (1400183,10693), -- Blasted Lands buffs
    (1400184,99), (1400184,1160), -- Demoralizing Roar / Demoralizing Shout
    (1400185,8118), -- Strength
    (1400186,8115), -- Agility
    (1400187,8099), -- Stamina
    (1400188,8096), -- Intellect
    (1400189,8112), -- Spirit
    (1400190,673), (1400190,3220), (1400190,8091), (1400190,11348), (1400190,11349), -- Elixir of Minor Defense / Armor / Greater Armor
    (1400191,11390), (1400191,17539), -- Arcane Elixir / Greater Arcane Elixir
    (1400192,7844), (1400192,26276), -- Fire Power / Greater Firepower
    (1400193,8182), (1400193,10476), (1400193,10477), (1400193,19888), -- Frost Resistance / Frost Resistance Aura
    (1400194,8185), (1400194,10534), (1400194,10535), (1400194,19891), -- Fire Resistance / Fire Resistance Aura
    (1400195,1038), (1400195,25895), -- Blessing of Salvation / Greater Blessing of Salvation
    (1400196,19740), (1400196,25782), -- Blessing of Might / Greater Blessing of Might
    (1400197,19740), (1400197,25782), -- Blessing of Might / Greater Blessing of Might
    (1400198,19742), (1400198,25894), -- Blessing of Wisdom / Greater Blessing of Wisdom
    (1400199,19742), (1400199,25894), -- Blessing of Wisdom / Greater Blessing of Wisdom
    (1400200,20217), (1400200,25898), -- Blessing of Kings / Greater Blessing of Kings
    (1400201,8836), (1400201,10626), (1400201,25360), -- Grace of Air
    (1400202,20217), (1400202,25898), -- Blessing of Kings / Greater Blessing of Kings
    (1400203,5020), (1400203,5021), (1400203,6114), (1400203,20875), (1400203,22789),
    (1400203,22790), (1400203,25037), (1400203,25722), (1400203,25804), -- Alcohol
    (1400204,1243), (1400204,8099), (1400204,21562), -- Power Word: Fortitude / Stamina / Prayer of Fortitude
    (1400205,8112), (1400205,14752), (1400205,27681), -- Spirit / Divine Spirit / Prayer of Spirit
    (1400206,1459), (1400206,8096), (1400206,16876), (1400206,23028), -- Arcane Intellect / Intellect / Arcane Brilliance
    (1400207,10060), (1400207,12042), -- Power Infusion / Arcane Power
    (1400208,7386), (1400208,8647), (1400208,15235), -- Sunder Armor / Expose Armor / Crystal Yield
    (1400209,132), -- Detect Invisibility
    (1400210,19977), (1400210,19978), (1400210,19979), (1400210,25890), -- Blessing of Light / Greater Blessing of Light
    (1400211,1784), (1400211,20580), -- Stealth / Shadowmeld
    (1400212,976), -- Shadow Protection
    (1400213,16329), (1400213,17038), -- Juju Might / Winterfall Firewater
    (1400214,7230), (1400214,17543), -- Fire Protection
    (1400215,7240), (1400215,17544), -- Frost Protection
    (1400216,7250), (1400216,17546), -- Nature Protection
    (1400217,7235), (1400217,17548), -- Shadow Protection
    (1400218,770), (1400218,11791), (1400218,13424), (1400218,17315), (1400218,20656),
    (1400218,21670), -- Faerie Fire / Puncture Armor
    (1400219,26681), (1400219,26682), -- Cologne / Perfume
    (1400220,8076), (1400220,8162), (1400220,8163), (1400220,10441), (1400220,25362), -- Strength of Earth
    (1400221,5677), (1400221,10491), (1400221,10493), (1400221,10494), -- Mana Spring
    (1400222,16191), (1400222,17355), (1400222,17360), -- Mana Tide
    (1400223,1126), (1400223,21849), -- Mark of the Wild / Gift of the Wild
    (1400224,976), (1400224,27683), -- Shadow Protection / Prayer of Shadow Protection
    (1400225,5760), (1400225,8692), (1400225,11398), -- Mind-numbing Poison / Mind-numbing Poison II / Mind-numbing Poison III
    (1400226,6343), (1400226,27648), -- Thunder Clap / Thunderfury
    (1400920,1243), (1400920,1459), (1400920,2367), (1400920,2374), (1400920,3160),
    (1400920,3164), (1400920,3166), (1400920,8096), (1400920,8099), (1400920,8112),
    (1400920,8115), (1400920,8118), (1400920,8212), (1400920,11328), (1400920,11334),
    (1400920,11396), (1400920,11405), (1400920,14752), (1400920,16323), (1400920,17535),
    (1400920,17537), (1400920,17538), (1400920,21562), (1400920,23028), (1400920,27681),
    (1400920,1250918), (1400920,1250940), (1400920,1250941), (1400920,1250974), (1400920,1250976),
    (1400920,1250978), (1400920,1250979), (1400920,1250981), (1400920,1250984), (1400920,1250985),
    (1400920,1250986), (1400920,1250988), (1400920,1250989), -- Strongest bonus per stat
    (1400921,10667), (1400921,10668), (1400921,10669), (1400921,10670), (1400921,10671),
    (1400921,10672), (1400921,10690), (1400921,10691), (1400921,10692), (1400921,10693),
    (1400921,24382), -- Blasted Lands and Spirit of Zanza
    (1400922,17626), (1400922,17627), (1400922,17628), (1400922,17629), (1400922,1293740),
    (1400922,1293741), (1400922,1293742), (1400922,1293743), -- Flasks
    (1400923,2378), (1400923,3593), (1400923,1250920), (1400923,1250928), (1400923,1250931), -- Maximum health elixirs
    (1400924,1250922), (1400924,1250924), (1400924,1250925), (1400924,1250926), -- Healing elixirs
    (1400925,24363), (1400925,1250942), (1400925,1250944), (1400925,1250948), -- Mana regeneration
    (1400926,5665), (1400926,1245249), -- Fury of the Bogling / Elixir of Minor Force
    (1400930,20185), (1400930,20344), (1400930,20345), (1400930,20346), -- Judgement of Light
    (1400931,20186), (1400931,20354), (1400931,20355); -- Judgement of Wisdom

-- 1 replaces, 3 takes the strongest matching effect, 4 keeps the stronger aura.
INSERT INTO spell_group_stack_rules (group_id, stack_rule) VALUES
    (1500,1), (1501,1), (1400100,4), (1400101,4), (1400102,4), (1400103,4),
    (1400104,4), (1400105,4), (1400106,4), (1400107,4), (1400108,4), (1400109,4),
    (1400110,4), (1400111,4), (1400112,4), (1400113,4), (1400114,4), (1400115,4),
    (1400116,4), (1400117,4), (1400118,4), (1400119,4), (1400120,4), (1400121,4),
    (1400122,4), (1400123,4), (1400124,4), (1400125,4), (1400126,4), (1400127,4),
    (1400128,4), (1400129,4), (1400130,4), (1400131,4), (1400132,4), (1400133,4),
    (1400134,4), (1400135,4), (1400136,4), (1400137,4), (1400138,4), (1400139,4),
    (1400140,4), (1400141,4), (1400142,4), (1400143,4), (1400144,4), (1400145,4),
    (1400146,4), (1400147,4), (1400148,4), (1400149,4), (1400150,4), (1400151,4),
    (1400152,4), (1400153,4), (1400154,4), (1400155,4), (1400156,4), (1400157,4),
    (1400158,4), (1400159,4), (1400160,4), (1400161,4), (1400162,4), (1400163,4),
    (1400164,4), (1400165,4), (1400166,4), (1400167,4), (1400168,4), (1400169,4),
    (1400170,4), (1400171,4), (1400172,4), (1400173,4), (1400174,4), (1400175,4),
    (1400176,4), (1400177,4), (1400178,1), (1400179,1), (1400180,1), (1400181,1),
    (1400182,1), (1400183,1), (1400184,4), (1400185,4), (1400186,4), (1400187,4),
    (1400188,4), (1400189,4), (1400190,4), (1400191,4), (1400192,4), (1400193,1),
    (1400194,1), (1400195,1), (1400196,1), (1400197,1), (1400198,1), (1400199,1),
    (1400200,1), (1400201,1), (1400202,1), (1400203,1), (1400204,4), (1400205,4),
    (1400206,4), (1400207,4), (1400208,4), (1400209,1), (1400210,1), (1400211,4),
    (1400212,4), (1400213,1), (1400214,4), (1400215,4), (1400216,4), (1400217,4),
    (1400218,1), (1400219,1), (1400220,1), (1400221,1), (1400222,1), (1400223,4),
    (1400224,4), (1400225,4), (1400226,4), (1400920,3), (1400921,1), (1400922,1),
    (1400923,4), (1400924,4), (1400925,4), (1400926,4), (1400930,1), (1400931,1);

COMMIT;
