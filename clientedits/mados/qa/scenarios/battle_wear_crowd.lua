-- Battle wear (client: battleWear) on many races at once: every citizen in sight takes it (MadosQAWearEverybody). Madosprobe:
--   Orgrimmar's Valley of Strength    -Map 1 -Place '1629.4,-4373.4,31.5,3.5'
--   Light's Hope Chapel               -Map 0 -Place '2283.0,-5322.0,89.5,3.0'
--   the Argent Tournament (10 races)  -Map 571 -Place '8609.2,664.9,550.7,4.97'
-- -TimeoutSeconds 150. Six directions, each clean and then worn, for battle_wear_sheet.py. Look for black, white or
-- flickering characters: the second worn picture of a direction is taken half a second after the first.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local shots, script, wake = 0, nil, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.4)
end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)

function WearCrowd()
    script = coroutine.create(function()
        SetCVar("battleWear", "1")
        MadosQAWearEverybody(true)
        SetView(1)
        CameraZoomIn(50)
        wait(2)
        CameraZoomOut(8)
        wait(2)
        for side = 1, 6 do
            MadosQAWear("all", 0, 0, 0, true)
            wait(0.5)
            Shot(("%d clean"):format(side))
            Log(("%d characters"):format(MadosQAWear("all", 0.8, 0.8, 0.8, true)))
            wait(side == 1 and 6 or 2)
            Shot(("%d worn"):format(side))
            Shot(("%d worn again"):format(side))
            FlipCameraYaw(60)
        end
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "UnitNameNPC", "0"}, {"hideui"}, {"wait", 8},
    {"run", "WearCrowd()"}, {"wait", 60}, {"quit"},
}
