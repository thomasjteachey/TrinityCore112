-- Before tri_spec_spell_reset.lua, after tri_spec.lua: Madosprobe (CenturionDev guid 200098, offline,
-- three specs) loses "Activate Tertiary Spec" from the spellbook, as a spell reset would do.
USE centuriondevcharacters;
DELETE FROM character_spell WHERE guid = 200098 AND spell = 63656;
SELECT name, talentGroupsCount, activeTalentGroup, online,
    (SELECT COUNT(*) FROM character_spell WHERE guid = 200098 AND spell = 63656) AS has_63656
FROM characters WHERE guid = 200098;
