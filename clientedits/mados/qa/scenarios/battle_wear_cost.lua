-- What battle wear costs (client: battleWear) with a crowd on screen that stays there, and blood on others by their own fighting.
-- Madosprobe among the soldiers at the Dark Portal in Hellfire (32 characters in view, 20 of them within 30 yards):
--   -Map 530 -Place '-261.8,1093.0,41.9,5.5' -TimeoutSeconds 240 -Sql scenarios\battle_wear_life_setup.sql
-- Every citizen takes wear here (MadosQAWearEverybody). Off, on, on, off, 0.7 s each, 32 times over: "COST" lines for
-- battle_wear_cost.py. This computer is busy, and two 5 s stretches of the same state were up to 3 ms a frame apart.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQARagdollSecure or MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.4)
end
local frames = 0
CreateFrame("Frame"):SetScript("OnUpdate", function() frames = frames + 1 end)

local function Window(on)
    SetCVar("battleWear", on and "1" or "0")
    wait(0.05)
    local worn = on and MadosQAWear("all", 1, 1, 1, true) or 0
    wait(0.15)
    local from, since = frames, GetTime()
    wait(0.5)
    Log(("COST %d %.4f %d"):format(on and 1 or 0, 1000 * (GetTime() - since) / (frames - from), worn))
end

local script
function WearCost()
    script = coroutine.create(function()
        MadosQAWearEverybody(true)
        SetCVar("battleWear", "1")
        CameraZoomIn(50)
        wait(1)
        CameraZoomOut(14)
        wait(1)
        MadosQAWear("all", 0, 0, 0, true)
        wait(0.5)
        Shot("crowd clean")
        Log(("%d characters worn"):format(MadosQAWear("all", 1, 1, 1, true)))
        wait(10)                                 -- the pipelines come one by one
        Shot("crowd worn, before measuring")
        for _ = 1, 32 do Window(false) Window(true) Window(true) Window(false) end
        SetCVar("battleWear", "1")
        wait(0.2)
        MadosQAWear("all", 1, 1, 1, true)
        wait(0.5)
        Shot("crowd worn, after measuring")
        -- By themselves from here on: soldiers and demons fight.
        MadosQAWear("all", 0, 0, 0, false)
        local bloody, late = {}, GetTime() + 40
        while GetTime() < late do
            Secure("TargetNearestFriend()")
            wait(0.2)
            local blood = MadosQAWearInfo("target")
            if blood and blood > 0.02 and not UnitIsUnit("target", "player") then
                bloody[UnitGUID("target")] = ("%s %.2f"):format(tostring(UnitName("target")), blood)
            end
            local count = 0
            for _ in pairs(bloody) do count = count + 1 end
            if count >= 3 then break end
        end
        local count = 0
        for _, text in pairs(bloody) do count = count + 1 Log("bloody: " .. text) end
        Check(count > 0, count .. " others got bloody by their own fighting")
        Shot("after their own fighting")
    end)
end
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "UnitNameNPC", "0"}, {"cvar", "maxFPS", "0"}, {"cvar", "maxfpsbk", "0"},
    {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 8}, {"run", "WearCost()"},
}
