-- The War for Tanaris (RTS): the command panel, a workshop, an army, a march to the nearest well.
-- Run together with tanaris_war_drive.sh, which starts the match and plays it over the dev
-- realm's console (.rts start / supplies / workshop / do / watch) and logs .rts state:
--   -TimeoutSeconds 2100 -Map 1 -Place '-7100,-3770,9,0'
-- CenturionDev needs Centurion.TanarisWar.Enable = 1. The shots are taken by what the panel
-- shows, not by the clock: 01 the panel at the start, 02 workshop and army, 03 following,
-- 04 at the well, then one a minute towards the Core while the computer runs both sides, until
-- the match is over.
local function Log(text)
    table.insert(MadosSelfTestLog, "WAR " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local lines = CreateFrame("Frame")
lines:RegisterEvent("CHAT_MSG_ADDON")
local seen = 0
lines:SetScript("OnEvent", function(self, event, prefix, message)
    if prefix == "CCGAME" and message:find("^RTS:") and not message:find("^RTS:D") and seen < 60 then
        seen = seen + 1
        Log(message)
    end
end)

function WarState(tag)
    local panel = CenturionTanarisWarFrame
    Log(("%s: panel %s, zone %s"):format(tag, tostring(panel and panel:IsShown()), tostring(GetRealZoneText())))
end

-- Waits for the panel, and quits after two minutes without a match instead of filming an empty camp.
local tries = 0
function WarWait()
    if CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown() then return end
    tries = tries + 1
    local at
    for index, step in ipairs(MadosSelfTestScenario) do
        if step[2] == "WarWait()" then at = index end
    end
    if tries < 24 then
        table.insert(MadosSelfTestScenario, at + 1, {"wait", 5})
        table.insert(MadosSelfTestScenario, at + 2, {"run", "WarWait()"})
    else
        Log("no match started")
        table.insert(MadosSelfTestScenario, at + 1, {"shot", "no match"})
        table.insert(MadosSelfTestScenario, at + 2, {"quit"})
    end
end

MadosSelfTestScenario = {
    {"wait", 10}, {"run", "WarWait()"}, {"wait", 15}, {"run", "WarState('start')"}, {"zoom", 20}, {"wait", 2}, {"shot", "panel"},
    {"wait", 45}, {"run", "WarState('army')"}, {"shot", "workshop and army"},
    {"wait", 25}, {"shot", "army"},
    {"wait", 60}, {"run", "WarState('march')"}, {"shot", "march"},
    {"run", "FlipCameraYaw(180)"}, {"zoom", 20}, {"wait", 60}, {"shot", "watch"}, {"run", "WarWatch()"},
}

-- One shot a minute until the panel goes, then the end of the match.
local minutes = 0
function WarWatch()
    local steps = MadosSelfTestScenario
    minutes = minutes + 1
    if CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown() and minutes < 25 then
        table.insert(steps, {"wait", 60})
        table.insert(steps, {"shot", "watch"})
        table.insert(steps, {"run", "WarWatch()"})
    else
        WarState("end")
        table.insert(steps, {"wait", 5})
        table.insert(steps, {"shot", "end"})
        table.insert(steps, {"quit"})
    end
end
