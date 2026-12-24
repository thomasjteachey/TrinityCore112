-- Mirror tools/dbc/tri_spec.py: Activate Tertiary Spec (63656), a copy of
-- Activate Secondary Spec (63644) whose effect picks the third talent spec.
-- One die side adds 1 to the base points, so 2 means spec 3.
USE dbc;

DROP TEMPORARY TABLE IF EXISTS tri_spec;
CREATE TEMPORARY TABLE tri_spec LIKE spell_lplus;
INSERT INTO tri_spec SELECT * FROM spell_lplus
WHERE ID = 63644 AND Name_Lang_enUS = 'Activate Secondary Spec' AND Effect_1 = 162;

UPDATE tri_spec SET
    ID = 63656, EffectBasePoints_1 = 2,
    Name_Lang_enUS = 'Activate Tertiary Spec',
    Description_Lang_enUS = 'Switch to your Tertiary Talent Specialization.',
    AuraDescription_Lang_enUS = 'Switch to your Tertiary Talent Specialization.';

REPLACE INTO spell_lplus SELECT * FROM tri_spec;
REPLACE INTO spell_bplus SELECT * FROM tri_spec;
DROP TEMPORARY TABLE tri_spec;
