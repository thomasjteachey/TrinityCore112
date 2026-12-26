-- The War for Tanaris (RTS): the command panel, a workshop, an army, a march to the nearest well.
-- Run together with tanaris_war_drive.sh, which starts the match and plays it over the dev
-- realm's console (.rts start / supplies / workshop / do / watch) and logs .rts state:
--   -TimeoutSeconds 900 -Map 1 -Place '-7100,-3770,9,0'
-- CenturionDev needs Centurion.TanarisWar.Enable = 1. The shots are taken by what the panel
-- shows, not by the clock: 01 the panel at the start, 02 workshop and army, 03 following,
-- 04 at the well, then one a minute while the computer runs both sides.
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

MadosSelfTestScenario = {
    {"wait", 75}, {"run", "WarState('start')"}, {"zoom", 20}, {"wait", 2}, {"shot", "panel"},
    {"wait", 45}, {"run", "WarState('army')"}, {"shot", "workshop and army"},
    {"wait", 25}, {"shot", "army"},
    {"wait", 60}, {"run", "WarState('march')"}, {"shot", "march"},
    {"wait", 60}, {"shot", "watch 1"}, {"wait", 60}, {"shot", "watch 2"},
    {"wait", 60}, {"shot", "watch 3"}, {"wait", 60}, {"shot", "watch 4"},
    {"run", "WarState('end')"}, {"wait", 60}, {"shot", "watch 5"},
    {"quit"},
}
