-- Third talent spec, end to end. Before the run (reset_tri_spec.sql): Madosprobe has one spec, no
-- talents and 300 gold, and stands in front of the Orgrimmar warrior trainer Grezz Ragefist
-- (map 1, 1981.6 -4797.2 56.6). The scenario buys the second and the third spec from him, spends
-- one point in spec 1 and two in spec 3 (the same talent: the first of the first tree, the one the
-- dev realm's talent data and the client's agree on), and switches 1 -> 3 -> 2 -> 3. "CHECK ok/FAIL"
-- lines in MadosSelfTestLog are the verdict. Run tri_spec_relog.lua afterwards for what a fresh
-- login sees; with a client built before the third spec it shows the two-spec view.
local TRAINER = "Grezz Ragefist"

local function Log(text)
    table.insert(MadosSelfTestLog, "TRISPEC " .. text)
end

function TriSpecCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

function TriSpecState(tag)
    Log(("%s: groups %s, active %s, unspent %s, money %s"):format(tag, tostring(GetNumTalentGroups()),
        tostring(GetActiveTalentGroup()), tostring(GetUnspentTalentPoints()), tostring(GetMoney())))
end

-- Rank of the first talent of a tab in one spec.
function TriSpecRank(tab, group)
    return (select(5, GetTalentInfo(tab, TriSpecTalent(tab), false, false, group)))
end

-- A first-row talent of the tab: learnable with no points spent.
function TriSpecTalent(tab)
    for index = 1, GetNumTalents(tab) do
        local _, _, tier = GetTalentInfo(tab, index)
        if tier == 1 then
            return index
        end
    end
end

function TriSpecGossip(pattern, confirm)
    local options = { GetGossipOptions() }
    local listed = {}
    for index = 1, #options / 2 do
        listed[#listed + 1] = index .. "=" .. options[index * 2 - 1] .. " (" .. options[index * 2] .. ")"
    end
    Log("gossip: " .. (#listed > 0 and table.concat(listed, "; ") or "none"))
    for index = 1, #options / 2 do
        if options[index * 2 - 1]:find(pattern) then
            SelectGossipOption(index, "", confirm)
            return
        end
    end
    Log("CHECK FAIL gossip option '" .. pattern .. "' is not offered")
end

-- With all three specs bought the trainer has no specialization row left.
function TriSpecNoOffer()
    local options = { GetGossipOptions() }
    local offered = 0
    for index = 1, #options / 2 do
        if options[index * 2 - 1]:find("Specialization") then
            offered = offered + 1
        end
    end
    Log("gossip rows: " .. #options / 2)
    TriSpecCheck("specialization rows with three specs", offered, 0)
end

-- The page above the gossip rows starts with this.
function TriSpecPage(want)
    local text = GetGossipText() or ""
    Log("page: " .. text:sub(1, 60):gsub("\n", " "))
    TriSpecCheck("page starts with '" .. want .. "'", text:sub(1, #want), want)
end

function TriSpecTabs()
    local shown = {}
    for index = 1, 4 do
        local tab = _G["PlayerSpecTab" .. index]
        shown[#shown + 1] = index .. "=" .. (tab and (tostring(tab.specIndex) .. (tab:IsShown() and "" or " hidden")) or "missing")
    end
    Log("spec tabs: " .. table.concat(shown, ", ") .. "; title " .. tostring(PlayerTalentFrameTitleText:GetText()))
end

MadosSelfTestScenario = {
    {"wait", 15},
    {"run", "TriSpecStartMoney = GetMoney() TriSpecState('start') TriSpecCheck('groups at start', GetNumTalentGroups(), 1)"},

    -- second spec, the stock purchase
    {"run", "MadosQASecure([[InteractUnit(\"" .. TRAINER .. "\")]])"}, {"wait", 3},
    {"run", "TriSpecGossip('Dual Specialization')"}, {"wait", 3},
    {"run", "TriSpecPage('Dual Specialization allows you to keep two')"},
    {"run", "TriSpecGossip('wish to learn Dual', true)"}, {"wait", 4},
    {"run", "TriSpecState('bought second') TriSpecCheck('groups after the second', GetNumTalentGroups(), 2)"
        .. " TriSpecCheck('price of the second, gold', (TriSpecStartMoney - GetMoney()) / 10000, 20)"},
    {"run", "CloseGossip()"}, {"wait", 2},

    -- third spec, the same rows with their new text
    {"run", "MadosQASecure([[InteractUnit(\"" .. TRAINER .. "\")]])"}, {"wait", 3},
    {"run", "TriSpecGossip('learn a Third Specialization')"}, {"wait", 3},
    {"run", "TriSpecPage('A Third Specialization allows you to keep three')"},
    {"shot", "trainer offers the third spec"},
    {"run", "TriSpecGossip('wish to learn a Third', true)"}, {"wait", 4},
    {"run", "TriSpecState('bought third') TriSpecCheck('groups after the third', GetNumTalentGroups(), 3)"
        .. " TriSpecCheck('price of the third, gold', (TriSpecStartMoney - GetMoney()) / 10000 - 20, 200)"},
    {"run", "TriSpecCheck('knows Activate Tertiary Spec like the secondary', IsSpellKnown(63656) and 1 or 0, IsSpellKnown(63644) and 1 or 0)"},
    {"run", "CloseGossip()"}, {"wait", 2},

    -- a third purchase is not offered
    {"run", "MadosQASecure([[InteractUnit(\"" .. TRAINER .. "\")]])"}, {"wait", 3},
    {"run", "TriSpecNoOffer()"}, {"wait", 2},
    {"run", "CloseGossip()"}, {"wait", 1},

    -- the talent window
    {"run", "TalentFrame_LoadUI() ShowUIPanel(PlayerTalentFrame)"}, {"wait", 2},
    {"run", "TriSpecTabs()"},
    {"run", "TriSpecCheck('third tab is spec3', PlayerSpecTab3.specIndex, 'spec3') TriSpecCheck('third tab shown', PlayerSpecTab3:IsShown() and 1 or 0, 1)"},
    {"shot", "talent window, spec 1"},
    {"run", "LearnTalent(1, TriSpecTalent(1))"}, {"wait", 3},
    {"run", "TriSpecCheck('spec 1 rank', TriSpecRank(1, 1), 1) TriSpecCheck('spec 3 rank', TriSpecRank(1, 3), 0)"},

    -- switch to the third spec and put two points where spec 1 has one
    {"run", "PlayerSpecTab3:Click()"}, {"wait", 1},
    {"run", "TriSpecTabs() TriSpecCheck('activate button shown', PlayerTalentFrameActivateButton:IsShown() and 1 or 0, 1)"},
    {"shot", "talent window, spec 3 selected"},
    {"run", "PlayerTalentFrameActivateButton:Click()"}, {"wait", 8},
    {"run", "TriSpecState('activated third') TriSpecCheck('active after 1 -> 3', GetActiveTalentGroup(), 3)"},
    {"run", "LearnTalent(1, TriSpecTalent(1))"}, {"wait", 3},
    {"run", "LearnTalent(1, TriSpecTalent(1))"}, {"wait", 3},
    {"run", "TriSpecCheck('spec 3 rank', TriSpecRank(1, 3), 2) TriSpecCheck('spec 1 rank kept', TriSpecRank(1, 1), 1)"
        .. " TriSpecCheck('spec 2 rank', TriSpecRank(1, 2), 0)"},
    {"shot", "talent window, spec 3 active"},

    -- 3 -> 2 -> 3
    {"run", "SetActiveTalentGroup(2)"}, {"wait", 8},
    {"run", "TriSpecState('activated second') TriSpecCheck('active after 3 -> 2', GetActiveTalentGroup(), 2)"
        .. " TriSpecCheck('spec 2 has no talents', TriSpecRank(1, 2), 0)"},
    {"run", "SetActiveTalentGroup(3)"}, {"wait", 8},
    {"run", "TriSpecState('back on third') TriSpecCheck('active after 2 -> 3', GetActiveTalentGroup(), 3)"
        .. " TriSpecCheck('spec 3 rank after the round trip', TriSpecRank(1, 3), 2)"},
    {"quit"},
}
