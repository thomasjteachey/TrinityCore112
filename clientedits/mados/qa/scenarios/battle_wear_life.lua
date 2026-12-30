-- Battle wear (client: battleWear), where it comes from and what takes it off, for real. The test account is no GM, so the
-- weather is set in the client (MadosQAWearWeather) and two places do the rest. Madosprobe, each time with
-- -Sql scenarios\battle_wear_life_setup.sql -TimeoutSeconds 240:
--   snow, fight, death   -Map 1 -Place '7766.5,-4100.8,697.6,2.66'   the graveyard by the Wintersaber rock, Winterspring:
--                        snow underfoot, snowfall, a Frostsaber that kills it, the ghost, back at the corpse: clean
--   mud, water           -Map 1 -Place '-1009.4,-4890.2,2.0,4.27'    Durotar's beach: dry, then in the rain; snow melts; fading;
--                        then into the sea. Sand muddies less than dirt; '-600.0,-4250.0,38.9,1.0' is dirt, without the sea.
-- Pictures go with "shot N" lines (battle_wear_sheet.py), "film" lines name the stretches for
-- make_battle_wear_gif.py, WEAR lines tell the numbers.
local Secure = MadosQARagdollSecure or MadosQASecure
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
ActionStatus:UnregisterAllEvents()

local shots, script, wake = 0, nil, 0
local filming, nextShot = false, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.35)
end
local function Weather(kind, strength) MadosQAWearWeather(kind, strength) end    -- 0 none, 1 rain, 2 snow
local function Info() return MadosQAWearInfo("player") end
local function Tell(label)
    local blood, mud, snow, shown, ground, weather, strength, depth = Info()
    if not blood then Log(label .. ": nothing remembered") return 0, 0, 0 end
    Log(("%s: blood %.3f mud %.3f snow %.3f, shown %.2f, ground %d, weather %d at %.2f, depth %.2f"):format(label, blood, mud, snow, shown, ground, weather, strength, depth))
    return blood, mud, snow, depth
end

CreateFrame("Frame"):SetScript("OnUpdate", function()
    local now = GetTime()
    if filming and now >= nextShot then
        nextShot = math.max(nextShot + filming, now)
        shots = shots + 1
        Screenshot()
    end
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then
            script = nil
            Log("done")
            ForceQuit()
        else
            wake = at
        end
    end
end)

-- Pictures at `rate` a second until FilmEnd.
local function FilmStart(label, rate)
    Log(("film %s from %d at %d a second"):format(label, shots + 1, rate))
    filming, nextShot = 1 / rate, GetTime()
end
local function FilmEnd()
    filming = false
    Log(("film ends at %d"):format(shots))
    wait(0.35)
end

local function Run(seconds)
    Secure("MoveForwardStart()")
    wait(seconds)
    Secure("MoveForwardStop()")
    wait(0.3)
end

local function Winterspring()
    Weather(0, 0)
    local _, _, before = Tell("start")
    wait(8)
    local _, _, lying = Tell("8 s in the snow")
    Check(lying > before or lying > 0.2, "snow underfoot leaves some")
    Shot("before the snowfall")
    Weather(2, 1)
    FilmStart("snow", 2)
    wait(6)
    local _, _, early = Tell("snowing, 6 s")
    wait(22)
    FilmEnd()
    local _, _, snow = Tell("snowing, 28 s")
    Check(snow > early and snow > 0.4, "it snows on the shoulders")
    Shot("after the snowfall")
    Weather(0, 0)

    -- The fight.
    Secure("TargetNearestEnemy()")
    wait(0.3)
    Log(("fighting %s, level %s"):format(tostring(UnitName("target")), tostring(UnitLevel("target"))))
    Secure("StartAttack()")
    Secure("MoveForwardStart()")
    local till = GetTime() + 5
    while GetTime() < till and not (UnitExists("target") and CheckInteractDistance("target", 3)) and not UnitAffectingCombat("player") do wait(0.1) end
    Secure("MoveForwardStop()")
    FilmStart("fight", 5)
    till = GetTime() + 75
    local most, half = 0, false
    while GetTime() < till and not UnitIsDeadOrGhost("player") do
        if not UnitExists("target") or UnitIsDead("target") then Secure("TargetNearestEnemy()") end
        Secure("StartAttack()")
        most = math.max(most, Info() or 0)
        if not half and most > 0.4 then
            half = true
            Tell("fighting")
        end
        wait(0.5)
    end
    wait(1)
    FilmEnd()
    Check(most > 0.15, ("a fight leaves blood (%.2f)"):format(most))
    if not UnitIsDeadOrGhost("player") then
        Check(false, "the Frostsaber killed the player")
        return
    end

    -- Dead, a ghost, alive again.
    wait(1.5)
    local lies = Tell("dead")
    Check(lies > 0.1, "the dead keep it")
    Shot("dead")
    RepopMe()
    wait(5)
    Tell("a ghost")
    Check((select(4, Info())) == 0, "nothing shows on a ghost")
    Shot("ghost")
    till = GetTime() + 45
    wait(math.min(GetCorpseRecoveryDelay() + 1, 45))
    while GetTime() < till and UnitIsDeadOrGhost("player") do
        RetrieveCorpse()
        wait(1)
    end
    local b, m, s = Tell("back at the corpse")
    Check(not UnitIsDeadOrGhost("player"), "alive again")
    Check(b < 0.1 and m == 0 and s < 0.1, "coming back to life cleans")
    wait(2)
    Shot("alive again")
end

local function Mud()
    MadosQAWear("player", 0, 0, 0.6, false)
    Weather(0, 0)
    wait(0.5)
    local _, before, white = Tell("start")
    wait(6)
    local _, _, less = Tell("6 s on")
    Check(less < white, "snow melts where it is not cold")
    Shot("dry")
    -- In a circle, so it stays where the ground is known.
    Secure("TurnLeftStart()")
    Run(8)
    local _, dry = Tell("ran 8 s on dry ground")
    local ground = select(5, Info())
    MadosQAWear("player", 0, 0, 0, false)
    Weather(1, 1)
    wait(1)
    Secure("TurnLeftStop()")
    Shot("raining")
    FilmStart("mud", 2)
    Secure("TurnLeftStart()")
    for k = 1, 4 do
        Run(9)
        Tell(("ran %d s in the rain"):format(9 * k))
    end
    Secure("TurnLeftStop()")
    FilmEnd()
    local _, wet = Tell("ran in the rain")
    Check(wet > (ground == 7 and 0.2 or 0.3) and wet > dry, "running in the rain makes muddy")
    Shot("muddy")
    Weather(0, 0)
    MadosQAWear("player", 0.8, 0.8, 0, false)
    wait(0.5)
    local b1, m1 = Tell("standing")
    wait(10)
    local b2, m2 = Tell("10 s later")
    Check(b2 < b1 and m2 < m1 and b2 > 0.7 and m2 > 0.7, "it fades by itself, slowly")
end

local function Water()
    Weather(0, 0)
    MadosQAWear("player", 0.9, 0.9, 0.6, true)
    wait(1.5)
    Tell("on the beach")
    Shot("on the beach")
    FilmStart("wash", 8)
    wait(1)
    MadosQAWear("player", 0.9, 0.9, 0.6, false)
    Secure("MoveForwardStart()")
    local till = GetTime() + 14
    local waded
    while GetTime() < till do
        local blood, mud, _, _, _, _, _, depth = Info()
        if not waded and depth > 0.12 and depth < 0.5 then waded = true Tell("wading") end
        if depth >= 0.5 and blood == 0 and mud == 0 then break end
        wait(0.1)
    end
    wait(1)
    Secure("MoveForwardStop()")
    wait(1)
    FilmEnd()
    local blood, mud, white, depth = Tell("in the sea")
    Check(depth >= 0.5, "the water is deep")
    Check(blood == 0 and mud == 0 and white == 0, "the water washes it all off")
    Shot("washed")
    -- And back on the beach it is still clean.
    Secure("MoveBackwardStart()")
    wait(9)
    Secure("MoveBackwardStop()")
    Tell("back on the beach")
    Shot("back on the beach")
end

function WearLife()
    script = coroutine.create(function()
        SetCVar("battleWear", "1")
        SetCVar("autoSelfCast", "0")
        CameraZoomIn(50)
        wait(1.5)
        CameraZoomOut(4.5)
        FlipCameraYaw(150)
        wait(0.5)
        SetMapToCurrentZone()
        local x, y = GetPlayerMapPosition("player")
        local zone = GetRealZoneText()
        Log(("in %s, %s, at %.2f %.2f"):format(tostring(zone), tostring(GetSubZoneText()), x, y))
        if zone == "Winterspring" then
            Winterspring()
        else
            local facing = MadosQAPadState and GetPlayerFacing()
            Mud()
            if y > 0.68 then
                -- Back to the way it faced, towards the sea.
                local till = GetTime() + 5
                Secure("TurnLeftStart()")
                while facing and GetTime() < till and math.abs((GetPlayerFacing() - facing + math.pi) % (2 * math.pi) - math.pi) > 0.12 do wait(0) end
                Secure("TurnLeftStop()")
                Water()
            end
        end
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 5},
    {"run", "WearLife()"}, {"wait", 185}, {"quit"},
}
