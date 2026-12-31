-- /fart: a squat and a small gas cloud behind the player (ChatHandler.cpp, HandleTextEmoteOpcode). Madosprobe, open ground:
--   -Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -TimeoutSeconds 240
-- Films it at noon, about 11 pictures a second, from the side, the front and behind; make_fart_gif.py makes the GIF.
local function Log(text) table.insert(MadosSelfTestLog, ("%.3f FART %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local heard = CreateFrame("Frame")
heard:RegisterEvent("CHAT_MSG_TEXT_EMOTE")
heard:SetScript("OnEvent", function(_, _, text) Log("CHECK ok said: " .. tostring(text)) end)
local script, wake, shots, filming, last = nil, 0, 0, false, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    local now = GetTime()
    if filming and now - last >= 0.06 then
        last, shots = now, shots + 1
        Log(("shot %d"):format(shots))
        Screenshot()
    end
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
local function Film(label)
    Log("film " .. label)
    filming = true
    wait(0.4)
    Log("emote")
    DoEmote("FART")
    wait(3)
    filming = false
    Log("cut")
    wait(1.5)
end
function FartFilm()
    script = coroutine.create(function()
        if MadosQABloodClock then MadosQABloodClock(12, 0) else Log("no clock in this build") end
        -- The character keeps the camera of the last run, whatever that was: the game's own view, 10 degrees down, 5.55 yards.
        ResetView(2) SetView(2) wait(1) FlipCameraYaw(90) wait(2)
        DoEmote("FART") wait(3)             -- the first time, the effect is loaded
        Film("side")
        FlipCameraYaw(40) wait(1)
        Film("front")
        FlipCameraYaw(-95) wait(1)
        Film("behind")
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"}, {"cvar", "cameraDistanceMoveSpeed", "50"},
    {"cvar", "UnitNameOwn", "0"}, {"cvar", "groundEffectDist", "1"}, {"cvar", "groundEffectDensity", "16"}, {"hideui"}, {"wait", 6}, {"run", "FartFilm()"}, {"wait", 60}, {"quit"},
}
