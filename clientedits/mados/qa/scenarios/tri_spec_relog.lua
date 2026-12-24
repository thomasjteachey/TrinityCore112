-- Third talent spec, what a login sees. Run after tri_spec.lua, which leaves Madosprobe with three
-- specs and the third active. With a tri-spec client the log must say 3 groups, active 3. With an
-- older client (two talent groups) the server shows the first and the third: 2 groups, active 2,
-- and group 2 carries the third spec's talent.
local function Log(text)
    table.insert(MadosSelfTestLog, "TRISPEC " .. text)
end

function TriSpecLogin(tag)
    local ranks = {}
    for group = 1, GetNumTalentGroups() do
        local spent = {}
        for tab = 1, GetNumTalentTabs() do
            spent[tab] = select(3, GetTalentTabInfo(tab, false, false, group))
        end
        ranks[#ranks + 1] = group .. "=" .. table.concat(spent, "/")
    end
    Log(("%s: groups %s, active %s, points by group %s"):format(tag, tostring(GetNumTalentGroups()),
        tostring(GetActiveTalentGroup()), table.concat(ranks, " ")))
end

MadosSelfTestScenario = {
    {"run", "TriSpecLogin('first frame in world')"},
    {"wait", 15},
    {"run", "TriSpecLogin('settled')"},
    {"run", "TalentFrame_LoadUI() ShowUIPanel(PlayerTalentFrame)"}, {"wait", 2},
    {"shot", "talent window after login"},
    {"quit"},
}
