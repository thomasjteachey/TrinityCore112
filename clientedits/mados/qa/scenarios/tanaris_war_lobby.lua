-- The War for Tanaris the way a player starts it: the Custom Games lobby.
--   -TimeoutSeconds 240 -Map 1 -Place '1581,-4409.4,7.8,5.66'
-- in Orgrimmar: the ones in the Gurubashi Arena are in the game modes' phases.
-- "CHECK ok/FAIL" lines are the verdict; the run ends when the war's panel shows, or after 25 s without it.
local function Log(text)
    table.insert(MadosSelfTestLog, "WARLOBBY " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local lines = CreateFrame("Frame")
lines:RegisterEvent("UI_ERROR_MESSAGE")
lines:RegisterEvent("CHAT_MSG_SYSTEM")
lines:SetScript("OnEvent", function(self, event, message) Log(event .. " " .. tostring(message)) end)

function LobbyTalk(name)
    MadosQASecure('TargetUnit("' .. name .. '") InteractUnit("target")')
    Log("talking to " .. tostring(UnitName("target")) .. " for " .. name .. ", near " .. tostring(CheckInteractDistance("target", 3)))
end

function LobbyPick(pattern, confirm)
    local options = { GetGossipOptions() }
    local rows = {}
    for index = 1, #options / 2 do
        rows[index] = options[index * 2 - 1]
    end
    for index, text in ipairs(rows) do
        if text:find(pattern) then
            Log("CHECK ok offered: " .. text)
            SelectGossipOption(index, "", confirm)
            return
        end
    end
    Log("CHECK FAIL '" .. pattern .. "' is not offered: " .. table.concat(rows, "; "))
end

local tries = 0
function LobbyWar()
    local steps = MadosSelfTestScenario
    tries = tries + 1
    local shown = CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown()
    if shown or tries >= 25 then
        Log(("CHECK %s the war's panel is %s, zone %s"):format(shown and "ok" or "FAIL", shown and "up" or "not up", tostring(GetRealZoneText())))
        table.insert(steps, {"wait", 2})
        table.insert(steps, {"shot", "in the war"})
        table.insert(steps, {"quit"})
    else
        table.insert(steps, {"wait", 1})
        table.insert(steps, {"run", "LobbyWar()"})
    end
end

MadosSelfTestScenario = {
    {"wait", 6}, {"cvar", "autointeract", "1"},
    {"run", "LobbyTalk('Custom Games')"}, {"wait", 3},
    {"run", "LobbyPick('Create a custom', true)"}, {"wait", 12},
    {"run", "LobbyTalk('Blue Team Captain')"}, {"wait", 5}, {"run", "LobbyPick('Join team Blue')"}, {"wait", 1},
    {"run", "CloseGossip()"}, {"run", "LobbyTalk('Chromie')"}, {"wait", 5},
    {"run", "LobbyPick('Select Battleground')"}, {"wait", 1}, {"run", "LobbyPick('^Battleground$')"}, {"wait", 1},
    {"run", "LobbyPick('War for Tanaris')"}, {"wait", 1}, {"shot", "lobby"},
    {"run", "LobbyPick('START PRIVATE GAME', true)"}, {"wait", 5}, {"run", "LobbyWar()"},
}
