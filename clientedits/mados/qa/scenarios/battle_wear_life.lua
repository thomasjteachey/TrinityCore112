-- Battle wear (client: battleWear), where it comes from. Nothing is set by hand here except for the blood before the swim.
-- Madosprobe in Dun Morogh, run with
--   -Place '-5660.3,-483.0,396.9,5.5' -TimeoutSeconds 330 -Sql scenarios\ragdoll_player_setup.sql
--   1. fine weather on whatever ground: nothing but what the ground gives;
--   2. snowfall (.wchange): the shoulders whiten; fine weather again off the snow: it melts;
--   3. bare ground in the rain, running: mud from the feet up; dry ground: less;
--   4. deep water: all of it off in a few seconds;
--   5. death keeps it, .revive cleans;
--   6. a real fight with a frostsaber: blood on both the player's sides of it, and it fades afterwards.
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
local function GM(command) SendChatMessage("." .. command, "SAY") end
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
        if coroutine.status(script) == "dead" then script = nil Log("done") else wake = at end
    end
end)
local system = CreateFrame("Frame")
system:RegisterEvent("CHAT_MSG_SYSTEM")
system:SetScript("OnEvent", function(_, _, text) Log("server: " .. text) end)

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

-- Goes there and gives the ground time to load.
local function Go(x, y, z, map, o)
    GM(("go xyz %s %s %s %d %s"):format(x, y, z, map, o or 0))
    wait(1)
    local till = GetTime() + 25
    while GetTime() < till and not (Info() and select(4, Info()) == 1) do wait(0.5) end
    wait(2.5)
end
local function Run(seconds)
    Secure("MoveForwardStart()")
    wait(seconds)
    Secure("MoveForwardStop()")
    wait(0.3)
end

function WearLife()
    script = coroutine.create(function()
        SetCVar("battleWear", "1")
        CameraZoomIn(50)
        wait(1.5)
        CameraZoomOut(4.5)
        FlipCameraYaw(150)
        GM("wchange 0 0")
        wait(2)
        Tell("start")
        Shot("start")

        -- 2. Snow.
        GM("wchange 2 1")
        FilmStart("snow", 2)
        wait(6)
        local _, _, early = Tell("snowing, 6 s")
        wait(20)
        FilmEnd()
        local _, _, snow = Tell("snowing, 26 s")
        Check(snow > early and snow > 0.25, "it snows on the shoulders")
        Shot("snowing 26 s")
        GM("wchange 0 0")

        -- 3. Mulgore's dirt and Dustwallow's marsh.
        Go(-1777.2, -198.8, -9.0, 1, 0.8)
        local _, before, melting = Tell("Mulgore")
        wait(8)
        local _, _, less = Tell("Mulgore, 8 s on")
        Check(less < melting or melting == 0, "the snow melts where it is not cold")
        Shot("melted")
        Go(-3150, -2910, 34, 1, 3.0)
        GM("wchange 1 1")
        wait(5)
        Tell("Dustwallow, raining")
        Shot("marsh before")
        FilmStart("mud", 6)
        for k = 1, 3 do
            Run(6)
            Secure("TurnLeftStart()")
            wait(1)
            Secure("TurnLeftStop()")
            Tell(("ran %d s"):format(6 * k))
        end
        FilmEnd()
        local _, after = Tell("Dustwallow, ran")
        Check(after > before + 0.1, "running there makes muddy")
        Shot("marsh after")

        -- 4. A swim.
        MadosQAWear("player", 0.8, 0.8, 0.5, false)
        wait(1)
        Shot("before the swim")
        GM("wchange 0 0")
        FilmStart("wash", 8)
        Go(-10500, 2250, -2, 0, 0)
        wait(3)
        FilmEnd()
        local blood, mud, white, depth = Tell("in the water")
        Check(depth >= 0.5, "the water is deep")
        Check(blood == 0 and mud == 0 and white == 0, "the water washes it all off")
        Shot("washed")

        -- 5. Death and back.
        Go(-1777.2, -198.8, -9.0, 1, 0.8)
        MadosQAWear("player", 0.9, 0.6, 0, false)
        wait(1)
        Tell("before dying")
        Shot("before dying")
        Secure("TargetUnit('player')")
        GM("die")
        wait(3)
        local lying = Tell("dead")
        Check(UnitIsDeadOrGhost("player") and lying > 0.5, "the dead keep it")
        Shot("dead")
        GM("revive")
        wait(3)
        local b, m = Tell("revived")
        Check(not UnitIsDeadOrGhost("player") and b == 0 and m == 0, "coming back to life cleans")
        Shot("revived")

        -- 6. A fight.
        GM("gm off")
        GM("modify hp 9000")
        wait(0.5)
        GM("npc add temp noloot 7434")
        wait(1.5)
        Secure("TargetNearestEnemy()")
        wait(0.3)
        Log("fighting " .. tostring(UnitName("target")))
        Secure("StartAttack()")
        FilmStart("fight", 8)
        local till = GetTime() + 20
        while GetTime() < till and UnitExists("target") and not UnitIsDead("target") do wait(0.25) end
        wait(1)
        FilmEnd()
        local bled = Tell("after the fight")
        Check(bled > 0.05, "a fight leaves blood")
        Shot("after the fight")
        wait(10)
        local faded = Tell("10 s later")
        Check(faded < bled or UnitAffectingCombat("player"), "it fades by itself out of combat")
        GM("gm on")
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 6},
    {"run", "WearLife()"}, {"wait", 205}, {"quit"},
}
