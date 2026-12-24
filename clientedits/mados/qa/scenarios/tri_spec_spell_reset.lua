-- Third talent spec after a spell reset. Run after tri_spec.lua with -Sql tri_spec_spell_reset.sql,
-- which takes "Activate Tertiary Spec" out of Madosprobe's spellbook. The server gives it back at
-- login, so the character can still leave the third spec and come back to it.
local function Check(what, got, want)
    table.insert(MadosSelfTestLog, ("TRISPEC CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end
TriSpecCheck = Check

MadosSelfTestScenario = {
    {"wait", 15},
    {"run", "TriSpecCheck('groups', GetNumTalentGroups(), 3) TriSpecCheck('active at login', GetActiveTalentGroup(), 3)"},
    {"run", "SetActiveTalentGroup(1)"}, {"wait", 8},
    {"run", "TriSpecCheck('active after 3 -> 1', GetActiveTalentGroup(), 1)"},
    {"run", "SetActiveTalentGroup(3)"}, {"wait", 8},
    {"run", "TriSpecCheck('active after 1 -> 3', GetActiveTalentGroup(), 3)"},
    {"quit"},
}
