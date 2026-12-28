-- What the Battlemaster lists, and that the War for Tanaris (104) is not on it: that one is started in
-- the Custom Games lobby only (its battleground_template level range is 255-255).
--   -TimeoutSeconds 120 -Map 1 -Place '1034,-2095.6,125.2,1.5'
local function Log(text)
    table.insert(MadosSelfTestLog, "BMLIST " .. text)
end

local names, tanaris, complete = {}, false, false
local lines = CreateFrame("Frame")
lines:RegisterEvent("CHAT_MSG_ADDON")
lines:SetScript("OnEvent", function(self, event, prefix, message)
    if prefix ~= "CCGAME" then return end
    if message:find("^BG:B:") then
        names[#names + 1] = message
        tanaris = tanaris or message:find("^BG:B:104:") ~= nil
    elseif message:find("^BG:END") then
        complete = true
    end
end)

function ListTalk()
    MadosQASecure('TargetUnit("Gargok") InteractUnit("target")')
    Log("talking to " .. tostring(UnitName("target")))
end

function ListPick()
    local options = { GetGossipOptions() }
    Log("gossip rows " .. #options / 2 .. ": " .. tostring(options[1]))
    if #options > 0 and not complete then SelectGossipOption(1) end
end

function ListCheck()
    for _, line in ipairs(names) do Log(line) end
    Log(("CHECK %s %d listed, Tanaris %s"):format(complete and #names > 0 and not tanaris and "ok" or "FAIL", #names, tanaris and "listed" or "not listed"))
end

MadosSelfTestScenario = {
    {"wait", 5}, {"run", "ListTalk()"}, {"wait", 2}, {"run", "ListPick()"}, {"wait", 3},
    {"run", "ListCheck()"}, {"shot", "Battlemaster"}, {"quit"},
}
