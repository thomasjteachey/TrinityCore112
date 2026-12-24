-- The hunter's Ranged bar waits at the Auto Shot line. Run after auto_shot_clip_setup.sql:
--   -Character Madoshunt -Place '1770.4,346.6,-62.2,6.09'
-- Shoots the dummy, then strafes left and right for 4.8 s in short steps (the platform ends in a
-- canal some 20 yd to the side, and the dummy has to be in front again at the end): the bar has
-- to sit on the line the whole time, run the aim after the stop and start over with the shot.
-- Then Auto Shot is switched off: the bar stays on the line.
local DUMMY = "Expert's Training Dummy"

local function Log(text)
    table.insert(MadosSelfTestLog, "HOLD " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function HoldCheck(what, ok)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", what))
end

local shots, lastShot = 0, nil
local listener = CreateFrame("Frame")
listener:RegisterEvent("PLAYER_SWING")
listener:SetScript("OnEvent", function(_, _, duration, kind)
    if kind == 2 then
        shots, lastShot = shots + 1, GetTime()
    end
end)

local function Line()
    local swing = UnitRangedDamage("player")
    return 1 - (swing * 0.5 / CenturionSwingTimer_GetRangedWeaponSpeed()) / swing
end

function HoldValue(tag)
    local frame = SwingTimerRangedFrame
    Log(("%s: bar %.3f (line %.3f), clock %s, %d shots, last %.2f s ago, auto shot %s, speed %.1f"):format(tag,
        frame.StatusBar:GetValue(), Line(), tostring(frame.StatusBar.TimeLabel:GetText()), shots,
        lastShot and GetTime() - lastShot or -1, tostring(IsAutoRepeatSpell(GetSpellInfo(75))), GetUnitSpeed("player")))
    return frame.StatusBar:GetValue()
end

function HoldOnLine(tag)
    local value = HoldValue(tag)
    HoldCheck(tag .. ": the bar is on the line", math.abs(value - Line()) < 0.01)
end

local stoppedAt, shotsAtStop
function HoldStop()
    MadosQASecure("StrafeRightStop()")
    stoppedAt, shotsAtStop = GetTime(), shots
end

function HoldAfterStop()
    HoldValue("after the stop")
    HoldCheck(("a shot went %.2f s after the stop (aim 0.45 s plus the server's tick)"):format((lastShot or 0) - stoppedAt),
        shots > shotsAtStop and lastShot - stoppedAt > 0.3 and lastShot - stoppedAt < 0.9)
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "showSwingTimer", "1"}, {"cvar", "rightClickAutoShot", "1"}, {"cvar", "autoRangedCombat", "1"},
    {"wait", 1},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 1},
    {"run", "MadosQASecure([[InteractUnit('target')]])"}, {"wait", 5},
    {"run", "HoldValue('shooting')"},
    {"run", "MadosQASecure('StrafeLeftStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeRightStop() StrafeLeftStart()')"}, {"wait", 0.8},
    {"run", "HoldOnLine('strafing 2.4 s') Screenshot()"},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeRightStop() StrafeLeftStart()')"}, {"wait", 0.8},
    {"run", "MadosQASecure('StrafeLeftStop() StrafeRightStart()')"}, {"wait", 0.8},
    {"run", "HoldOnLine('strafing 4.8 s')"},
    {"run", "HoldStop()"}, {"wait", 0.25},
    {"run", "HoldValue('0.25 s after the stop')"},
    {"wait", 1.2},
    {"run", "HoldAfterStop()"},
    {"wait", 3},
    {"run", "MadosQASecure('StopAttack() ClearTarget()')"}, {"wait", 5},
    {"run", "HoldOnLine('Auto Shot off for 5 s')"},
    {"shot", "waiting at the line, Auto Shot off"},
    {"cvar", "showSwingTimer", "0"},
    {"wait", 1},
    {"quit"},
}
