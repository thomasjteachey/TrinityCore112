-- /fart: a pose of its own and a gas cloud that stays where it was let out (centurion-mados, UnitFart.cpp). Madosprobe, open
-- ground, about 50 s:  -Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -TimeoutSeconds 180
-- Films it at noon from the side and from behind, then runs away from a cloud, breaks a pose off with a step, and says /fart
-- for real, through the server. make_fart_gif.py makes the GIF.
local function Log(text) table.insert(MadosSelfTestLog, ("%.3f FART %s"):format(GetTime(), text)) end
local function Check(fine, text) Log((fine and "CHECK ok " or "CHECK FAIL ") .. text) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local heard = CreateFrame("Frame")
local said = 0
heard:RegisterEvent("CHAT_MSG_TEXT_EMOTE")
heard:SetScript("OnEvent", function(_, _, text) said = said + 1 Log("said: " .. tostring(text)) end)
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
local function Film(label, seconds, act)
    Log("film " .. label)
    filming = true
    wait(0.3)
    act()
    wait(seconds)
    filming = false
    Log("cut")
    wait(1.2)
end
function FartFilm()
    script = coroutine.create(function()
        if MadosQABloodClock then MadosQABloodClock(12, 0) else Log("no clock in this build") end
        ResetView(2) SetView(2) wait(1) FlipCameraYaw(90) wait(2)
        local clouds, poses, cut = MadosQAFart()
        Film("side", 6.5, function()
            MadosQAFart(true)
            Check(select(7, MadosQAFart()), "the pose has begun")
            Check(MadosQAFart() == clouds, "no cloud before its time")
            MadosQAFart(true)           -- a second one in the middle of it does nothing
        end)
        local c, p, k = MadosQAFart()
        Check(c == clouds + 1 and p == poses + 1 and k == cut, ("one cloud, one pose, none cut: %d %d %d"):format(c - clouds, p - poses, k - cut))
        Check(not select(7, MadosQAFart()), "the pose is over")
        FlipCameraYaw(65) wait(1)
        Film("behind", 3.6, function() MadosQAFart(true) end)
        FlipCameraYaw(-65) wait(1)
        -- Away from the cloud.
        local x, y, z
        Film("away", 4, function()
            MadosQAFart(true)
            wait(1.6)
            x, y, z = select(4, MadosQAFart())
            MadosQASecure("MoveForwardStart()")
            wait(1.2)
            MadosQASecure("MoveForwardStop()")
        end)
        local c2, p2, k2, x2, y2, z2 = MadosQAFart()
        Check(k2 == cut + 1, "walking ends the pose: " .. (k2 - cut))
        Check(c2 == clouds + 3 and x2 == x and y2 == y and z2 == z, "the cloud stayed where it was let out")
        -- A step before the cloud's time: it comes there and then.
        MadosQAFart(true) wait(0.4)
        MadosQASecure("MoveForwardStart()") wait(0.25) MadosQASecure("MoveForwardStop()")
        local c3, _, k3 = MadosQAFart()
        Check(c3 == clouds + 4 and k3 == cut + 2, ("cut short: %d clouds, %d cut"):format(c3 - clouds, k3 - cut))
        wait(1)
        -- On the run there is no pose, only the cloud.
        MadosQASecure("MoveForwardStart()") wait(0.4)
        MadosQAFart(true) wait(0.1)
        local c4, p4 = MadosQAFart()
        MadosQASecure("MoveForwardStop()")
        Check(c4 == clouds + 5 and p4 == poses + 4, ("on the run: %d clouds, %d poses"):format(c4 - clouds, p4 - poses))
        wait(1.5)
        -- And the way every player does it.
        DoEmote("FART") wait(4)
        local c5 = MadosQAFart()
        Check(c5 == clouds + 6 and said == 1, ("through the server: %d clouds, said %d"):format(c5 - clouds, said))
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"}, {"cvar", "cameraDistanceMoveSpeed", "50"},
    {"cvar", "UnitNameOwn", "0"}, {"cvar", "groundEffectDist", "1"}, {"cvar", "groundEffectDensity", "16"}, {"hideui"}, {"wait", 4}, {"run", "FartFilm()"}, {"wait", 80}, {"quit"},
}
