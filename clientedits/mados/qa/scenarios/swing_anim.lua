-- Melee swings of your own character (client: SwingGuard, rules checked offline by test_swing_guard.py). Run with
--   -Place '1781.2,344.5,-62.2,6.09'   (Undercity War Quarter, 3 yd in front of the Expert's Training Dummy)
-- The warrior hits the dummy and is filmed from the side at 12 pictures a second: standing, with Battle Shout and
-- Heroic Strike between the swings, and while strafing. The pictures are the verdict: every PLAYER_SWING in the log
-- shows as a swing, a shout shows as a shout, and no swing shows twice while strafing.
local DUMMY = "Expert's Training Dummy"
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f SWINGANIM %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext, swings = 0, 0, 0, 0
function AnimBurst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local watcher = CreateFrame("Frame")
watcher:RegisterEvent("PLAYER_SWING")
watcher:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED")
watcher:SetScript("OnEvent", function(_, event, a, b)
    if event == "PLAYER_SWING" then swings = swings + 1 end
    if event == "PLAYER_SWING" or a == "player" then Log(("%s %s %s at shot %d"):format(event, tostring(a), tostring(b), shotCount)) end
end)
watcher:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
end)

function AnimResult()
    Log(("CHECK %s swings seen: %d, %d pictures"):format(swings >= 6 and "ok" or "FAIL", swings, shotCount))
end

MadosSelfTestScenario = {
    {"wait", 12}, {"cvar", "nameplateShowEnemies", "0"}, {"cvar", "profanityFilter", "0"}, {"zoom", -50}, {"wait", 1}, {"zoom", 6},
    {"run", "FlipCameraYaw(75)"}, {"wait", 1},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 0.5}, {"hideui"},
    {"run", "MadosQASecure('AttackTarget()')"},
    {"run", "AnimBurst('standing', 5)"}, {"wait", 5.5},
    {"run", "AnimBurst('with abilities', 6)"}, {"wait", 0.5},
    {"run", "MadosQASecure([[CastSpellByName('Battle Shout')]])"}, {"wait", 1.6},
    {"run", "MadosQASecure([[CastSpellByName('Heroic Strike')]])"}, {"wait", 4.5},
    {"run", "AnimBurst('strafing', 6)"},
    {"run", "MadosQASecure('StrafeLeftStart()')"}, {"wait", 0.4},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeRightStop() StrafeLeftStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeRightStop() StrafeLeftStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeRightStop() StrafeLeftStart()')"}, {"wait", 0.4},
    {"run", "MadosQASecure('StrafeLeftStop()')"}, {"wait", 2},
    {"run", "AnimResult() MadosQASecure('StopAttack()')"},
    {"quit"},
}
