-- What blood spray (bloodSpray) and battle wear (battleWear) cost with thirty in a close fight on the screen, and the longest frame at
-- the first blood of a session. run_blood_spray.ps1 -Exe <exe> -Part cost: Madosprobe among the soldiers at the Dark Portal
-- in Hellfire, whose thirty nearest hit each other with blows made up on this client (MadosQABloodMelee: the same fight every time, one
-- blow each every 1.5 s, 20 a second, where the limit for other people's fights is). Citizens take wear here (MadosQAWearEverybody).
-- He logs in with both settings at 0 and with no pipelines kept from an earlier start, as a player who has just updated:
--   first   10 s of the fight without either, 5 s with the spray, 10 s with both
--   spray   off, on, on, off, ten times over, 1.5 s each, everybody worn the same all the time
--   wear    off, on, on, off, twelve times over, spray off, everybody worn as much as there is
-- "COST <what> <on> <ms a frame> <longest> <frames>" lines are for blood_spray_report.py.
local FIGHTERS, EVERY, REACH = 30, 1500, 45

local function Log(text) table.insert(MadosSelfTestLog, ("%.3f SPRAY %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.6)
end

-- Every frame by the finest clock there is.
local frames, longest, last = 0, 0, nil
debugprofilestart()
CreateFrame("Frame"):SetScript("OnUpdate", function()
    local now = debugprofilestop()
    if last then
        frames = frames + 1
        longest = math.max(longest, now - last)
    end
    last = now
end)
local function Measure(what, on, seconds)
    frames, longest = 0, 0
    local from = last
    wait(seconds)
    local ms = (last - from) / math.max(frames, 1)
    Log(("COST %s %d %.4f %.2f %d"):format(what, on, ms, longest, frames))
    return ms, longest
end
local function Fighters() return MadosQABloodMelee(FIGHTERS, EVERY, REACH) end

local script, wake = nil, 0
function SprayCost()
    script = coroutine.create(function()
        Check(GetCVar("bloodSpray") == "0" and tonumber(GetCVar("battleWear")) == 0, "both are off since the login")
        MadosQAWearEverybody(true)
        CameraZoomIn(50)
        wait(1)
        CameraZoomOut(14)
        wait(9)
        Shot("crowd")
        local count = Fighters()
        Check(count >= 20, count .. " fight")
        wait(3)                                             -- their moves and sounds come off the disk
        local quiet = 0
        for second = 1, 10 do quiet = math.max(quiet, select(2, Measure("first-none", second, 1))) end
        MadosQABloodSpray(true)
        SetCVar("bloodSpray", "1")
        local first = 0
        for second = 1, 5 do first = math.max(first, select(2, Measure("first-spray", second, 1))) end
        SetCVar("battleWear", "0.5")
        local worn = 0
        for second = 1, 10 do worn = math.max(worn, select(2, Measure("first-both", second, 1))) end
        Log(("FIRST longest frame: %.1f ms in the fight without blood, %.1f with the first spray, %.1f with the first stains"):format(quiet, first, worn))
        Check(first - quiet < 50, "the first spray holds up no frame for 50 ms")
        Check(worn - quiet < 50, "the first stains hold up no frame for 50 ms")
        Check(select(2, MadosQABloodSpray()) > 20, select(2, MadosQABloodSpray()) .. " sprays so far")
        Shot("both on")

        -- Everybody the same all the time: what is left between off and on is the drops alone.
        MadosQAWear("all", 0.5, 0, 0, true)
        wait(1)
        MadosQABloodSpray(true)
        local pictured
        for _ = 1, 10 do
            for _, on in ipairs({ 0, 1, 1, 0 }) do
                SetCVar("bloodSpray", tostring(on))
                wait(0.8)
                Measure("spray", on, 1.5)
                if on == 1 and not pictured then pictured = true Shot("spray on") end
            end
        end
        local _, sprays, _, _, left, thrown, _, most, _, _, _, _, _, _, us, usMost = MadosQABloodSpray()
        Log(("SPRAYS %d, %d left to the game's spurt, %d drops, %d in the air at most, %.1f us a frame on the processor, %.1f at most"):format(
            sprays, left, thrown, most, us, usMost))
        Check(sprays > 200, sprays .. " sprays measured")

        SetCVar("bloodSpray", "0")
        SetCVar("battleWear", "1")
        wait(0.3)
        Log(("%d characters worn"):format(MadosQAWear("all", 1, 1, 1, true)))
        wait(4)
        Shot("everybody worn")
        for _ = 1, 12 do
            for _, on in ipairs({ 0, 1, 1, 0 }) do
                SetCVar("battleWear", tostring(on))
                wait(0.1)
                if on == 1 then MadosQAWear("all", 1, 1, 1, true) end
                wait(0.2)
                Measure("wear", on, 0.7)
            end
        end
        MadosQABloodMelee(0)
        Shot("after")
    end)
end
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
    {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 8}, {"run", "SprayCost()"},
}
