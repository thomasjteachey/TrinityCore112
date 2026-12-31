-- /fart: a squat and a small gas cloud behind the player (ChatHandler.cpp, HandleTextEmoteOpcode). Madosprobe, open ground:
--   -Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -TimeoutSeconds 240
-- Seen from the side, three times over, then twice in a row quickly.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f FART %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local heard = CreateFrame("Frame")
heard:RegisterEvent("CHAT_MSG_TEXT_EMOTE")
heard:SetScript("OnEvent", function(_, _, text) Log("CHECK ok said: " .. tostring(text)) end)
local script, wake, shots = nil, 0, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.2)
end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
function FartLook()
    script = coroutine.create(function()
        CameraZoomIn(50) wait(1) CameraZoomOut(6) FlipCameraYaw(90) wait(1.5)
        for round = 1, 3 do
            DoEmote("FART")
            for i = 1, 9 do Shot(("round %d, %d"):format(round, i)) end
            wait(2)
        end
        DoEmote("FART") wait(0.3) DoEmote("FART")
        for i = 1, 9 do Shot("twice " .. i) end
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"}, {"cvar", "cameraSmoothStyle", "0"},
    {"hideui"}, {"wait", 5}, {"run", "FartLook()"}, {"wait", 60}, {"quit"},
}
