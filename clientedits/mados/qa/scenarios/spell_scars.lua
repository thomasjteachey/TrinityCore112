-- What fire and frost leave on the ground (centurion-mados, SpellScars.cpp). Madosprobe on open grass, about 90 s:
--   -Map 1 -Place '-1777.2,-198.8,-9.0,0.8' -TimeoutSeconds 200
-- Real spells first, through the server, then marks of the harness's own; films "fire" and "frost" for make_spell_scars_gif.py.
local function Log(text) table.insert(MadosSelfTestLog, ("%.3f SCARS %s"):format(GetTime(), text)) end
local function Check(fine, text) Log((fine and "CHECK ok " or "CHECK FAIL ") .. text) end
local told = CreateFrame("Frame")       -- what the realm answers: a spell it refuses leaves no mark
told:RegisterEvent("CHAT_MSG_SYSTEM") told:RegisterEvent("UI_ERROR_MESSAGE")
told:SetScript("OnEvent", function(_, _, text) Log("told " .. tostring(text)) end)
ActionStatus:UnregisterAllEvents()
local script, wake, filming, last = nil, 0, false, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    local now = GetTime()
    if filming and now - last >= 0.09 then last = now Screenshot() end
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
local function Film(label, seconds, act)
    Log("film " .. label)
    filming = true
    wait(0.4) act() wait(seconds)
    filming = false
    wait(1.2)
end
local function GM(text) SendChatMessage(text, "SAY") end
local function Show(label, pause) wait(pause or 0.3) Log("still " .. label) Screenshot() wait(1.2) end
local snaps = 0
local function Hour(hour) snaps = snaps + 1 SetCVar("hdTime", hour) SetCVar("hdDayNightSnap", snaps) end
local function Gone() SetCVar("spellScars", "0") wait(0.3) SetCVar("spellScars", "1") wait(0.3) end
local function Rate(seconds)
    local frames, from, count = CreateFrame("Frame"), GetTime(), 0
    frames:SetScript("OnUpdate", function() count = count + 1 end)
    wait(seconds)
    frames:SetScript("OnUpdate", nil)
    return count / (GetTime() - from)
end
function ScarsRun()
    script = coroutine.create(function()
        seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
        Hour(12) GM(".gm on") wait(0.3)
        GM(".modify mana 20000 20000") wait(0.3) GM(".cheat cooldown on")   -- an orc warrior has no mana, and no cheat helps
        ResetView(4) SetView(4) wait(1) CameraZoomOut(5) wait(2)           -- thirty degrees down
        Check(GetCVar("spellScars") == "1", "on by default")
        Show("before")
        local before = Rate(2)
        Film("frost", 3.5, function() GM(".cast self 10230") end)          -- Frost Nova on fresh grass
        local fire, frost, cover, runs, ms, grass = MadosQAScars()
        Check(fire == 0 and frost == 1, ("Frost Nova: %d fire, %d frost"):format(fire, frost))
        Film("fire", 5, function() GM(".cast self 11113") end)             -- Blast Wave burns through it
        fire, frost, cover, runs, ms, grass = MadosQAScars()
        Check(fire == 1 and frost == 1, ("and Blast Wave: %d fire, %d frost"):format(fire, frost))
        Check(cover > 0.8, ("cover %.2f"):format(cover))
        Check(runs > 0, ("painted %d times, %.3f ms"):format(runs, ms))
        Check(grass < 0.4, ("grass left %.2f"):format(grass))
        Film("strike", 7, function() GM(".cast dist 10216 15") end)        -- Flamestrike ahead, three seconds' cast
        fire, frost = MadosQAScars()
        Check(fire == 2 and frost == 1, ("and Flamestrike: %d fire, %d frost"):format(fire, frost))
        GM(".npc add temp noloot 2956") wait(1)                            -- a plainstrider, where we stand in our burn
        MadosQASecure("TargetNearestEnemy()") wait(0.5)
        local had = MadosQAScars()
        for _ = 1, 4 do                                                    -- it may have walked behind us
            GM(".cast 133") wait(3.5)
            if MadosQAScars() > had then break end
            MadosQASecure("TurnLeftStart()") wait(0.5) MadosQASecure("TurnLeftStop()") wait(0.3)
        end
        Check(MadosQAScars() == had + 1, ("a Fireball leaves a mark of its own, in an old burn too: %d, then %d fire"):format(had, (MadosQAScars())))
        Show("bolt")
        had = MadosQAScars()
        Check(UnitExists("target") and not UnitIsDead("target"), "the plainstrider is still there")
        GM(".cast 133 triggered") wait(2.5)
        Check(MadosQAScars() == had, "one that came by itself leaves none")
        -- The switch.
        SetCVar("spellScars", "0") wait(0.5)
        fire, frost = MadosQAScars()
        Check(fire == 0 and frost == 0, "switched off: nothing left")
        Show("off") SetCVar("spellScars", "1") wait(0.3)
        -- A battlefield, and what it costs.
        for i = 0, 11 do
            local a = i * 2.4
            MadosQAScar(i % 3 == 0 and 1 or nil, 4 + i * 1.6, 8 * math.sin(a), 2 + (i % 4) * 1.5)
        end
        Show("field", 2.5)
        Hour(23) Show("night", 2) Hour(12) wait(1)
        for i = 0, 63 do MadosQAScar(i % 2 == 0 and 1 or nil, (i % 8) * 8 - 20, math.floor(i / 8) * 8 - 28, 5) end
        wait(1)
        local after = Rate(3)
        fire, frost, cover, runs, ms = MadosQAScars()
        Check(fire + frost <= 64, ("%d marks at most"):format(fire + frost))
        Log(("cost: %.1f fps without, %.1f with %d marks, %.3f ms on the card"):format(before, after, fire + frost, ms))
        Show("many")
        -- A burn heals little by little: its three minutes in six seconds.
        Gone() MadosQAScars(30)
        local early, late, short, grown, _ = 0, 0, 1, 1
        Film("heal", 3.5, function()
            MadosQAScar(nil, 5, 0, 8) wait(1)
            early, _, _, short = select(3, MadosQAScars()) wait(3)
            late, _, _, grown = select(3, MadosQAScars())
        end)
        Check(early > 0.7 and late < 0.5 and late > 0.1, ("the burn after half a minute %.2f, after two %.2f"):format(early, late))
        Check(grown > short + 0.2, ("its grass %.2f, then %.2f"):format(short, grown))
        fire = MadosQAScars()
        Check(fire == 0, "the mark is gone after its time") Show("healed")
        Hour(-1) GM(".modify mana 1 1") wait(0.3) GM(".cheat cooldown off") wait(0.3) GM(".gm off") wait(0.5)
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"}, {"cvar", "cameraDistanceMoveSpeed", "50"},
    {"cvar", "UnitNameOwn", "0"}, {"cvar", "groundEffectDist", "140"}, {"cvar", "groundEffectDensity", "64"}, {"hideui"}, {"wait", 4}, {"run", "ScarsRun()"}, {"wait", 130}, {"quit"},
}
