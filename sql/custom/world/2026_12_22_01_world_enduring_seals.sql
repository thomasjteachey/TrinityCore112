-- Apply with the new Spell.dbc and Talent.dbc. Keep the two surviving ranks
-- in the same chain so Judgement finds either rank of Sanctified Seals.
DELETE FROM `spell_ranks`
WHERE `first_spell_id` = 20091 OR (`first_spell_id` = 81279 AND `spell_id` = 81281);
