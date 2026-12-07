-- Add before END STEPS in helper.spMakeLPlusTalents so the procedure assigns
-- the client index and remaps prerequisites with the rest of Marksmanship.
INSERT INTO dbc.talent_temp (
    ID, TabID, TierID, ColumnIndex, SpellRank_1, SpellRank_2, SpellRank_3,
    SpellRank_4, SpellRank_5, SpellRank_6, SpellRank_7, SpellRank_8, SpellRank_9,
    PrereqTalent_1, PrereqTalent_2, PrereqTalent_3, PrereqRank_1, PrereqRank_2,
    PrereqRank_3, Flags, RequiredSpellID, CategoryMask_1, CategoryMask_2
)
SELECT 2135, TabID, TierID, ColumnIndex, 81542, 0, 0, 0, 0, 0, 0, 0, 0,
       PrereqTalent_1, PrereqTalent_2, PrereqTalent_3, PrereqRank_1, PrereqRank_2,
       PrereqRank_3, Flags, RequiredSpellID, CategoryMask_1, CategoryMask_2
FROM dbc.talent_temp
WHERE TabID = 363 AND TierID = 6 AND SpellRank_1 = 19434;
