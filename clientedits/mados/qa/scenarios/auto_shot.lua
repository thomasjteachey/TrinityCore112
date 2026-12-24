-- Right-click Auto Shot and the Auto Attack / Auto Shot switch, on the hunter. Run with
--   -Character Madoshunt -Place '1770.4,346.6,-62.2,6.09'
-- (Undercity War Quarter, 14 yd in front of the Expert's Training Dummy, facing it.)
-- A  right-click at range starts Auto Shot
-- B  running into melee range switches to Auto Attack
-- C  backing out switches back to Auto Shot
-- D  "Right-click starts Auto Shot" off: a right-click at range starts no Auto Shot
-- E  "Switch between..." off: a right-click at range still starts Auto Shot, and it does not
--    switch in melee range
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local DUMMY = "Expert's Training Dummy"
local AUTO_SHOT = GetSpellInfo(75)

local function Log(text)
    table.insert(MadosSelfTestLog, "SHOT " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function ShotCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local swings, mark = { [0] = 0, [1] = 0, [2] = 0 }, { [0] = 0, [1] = 0, [2] = 0 }
local listener = CreateFrame("Frame")
listener:RegisterEvent("PLAYER_SWING")
listener:RegisterEvent("START_AUTOREPEAT_SPELL")
listener:RegisterEvent("STOP_AUTOREPEAT_SPELL")
listener:RegisterEvent("PLAYER_ENTER_COMBAT")
listener:RegisterEvent("PLAYER_LEAVE_COMBAT")
listener:RegisterEvent("UI_ERROR_MESSAGE")
listener:SetScript("OnEvent", function(_, event, a, b)
    if event == "PLAYER_SWING" then
        swings[b] = (swings[b] or 0) + 1
        Log(("%.2f PLAYER_SWING duration %.2f type %s"):format(GetTime(), a, tostring(b)))
    else
        Log(("%.2f %s %s"):format(GetTime(), event, tostring(a or "")))
    end
end)

function ShotMark()
    for kind = 0, 2 do mark[kind] = swings[kind] end
end

-- swings of one kind since the last ShotMark()
function ShotSince(kind)
    return swings[kind] - mark[kind]
end

function ShotAuto()
    return IsAutoRepeatSpell(AUTO_SHOT) and 1 or 0
end

function ShotInfo()
    Log(("level %s %s, knows Auto Shot %s (%s), ranged %s, ammo %s"):format(tostring(UnitLevel("player")),
        tostring(select(2, UnitClass("player"))), tostring(IsSpellKnown(75)), tostring(AUTO_SHOT),
        tostring(GetInventoryItemLink("player", 18)), tostring(GetInventoryItemCount("player", 0))))
end

function ShotState(tag)
    Log(("%s: target %s, melee range %s, auto shot %s, since mark mh %d ranged %d, ranged bar %s, main hand bar %s"):format(tag,
        tostring(UnitName("target")), tostring(CheckInteractDistance("target", 3)), tostring(ShotAuto()),
        ShotSince(0), ShotSince(2), tostring(SwingTimerRangedFrame and SwingTimerRangedFrame:IsShown()),
        tostring(SwingTimerMainHandFrame and SwingTimerMainHandFrame:IsShown())))
end

local TARGET = "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"
local RIGHT_CLICK = "MadosQASecure([[InteractUnit('target')]])"
local STOP = "MadosQASecure('StopAttack() ClearTarget()')"

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "ShotInfo()"},
    {"cvar", "showSwingTimer", "1"}, {"cvar", "rightClickAutoShot", "1"}, {"cvar", "autoRangedCombat", "1"},
    {"wait", 1},

    -- A
    {"run", TARGET}, {"wait", 1}, {"run", "ShotMark()"},
    {"run", RIGHT_CLICK}, {"wait", 6},
    {"run", "ShotState('A right-click at range')"},
    {"run", "ShotCheck('A auto shot running', ShotAuto(), 1)"},
    {"run", "ShotCheck('A ranged swings', ShotSince(2) >= 1 and 1 or 0, 1)"},
    {"run", "ShotCheck('A no melee swings', ShotSince(0), 0)"},
    {"shot", "A auto shot at range"},

    -- B
    {"run", "ShotMark() MadosQASecure('MoveForwardStart()')"}, {"wait", 1.6},
    {"run", "MadosQASecure('MoveForwardStop()')"}, {"wait", 6},
    {"run", "ShotState('B in melee range')"},
    {"run", "ShotCheck('B auto shot stopped', ShotAuto(), 0)"},
    {"run", "ShotCheck('B melee swings', ShotSince(0) >= 1 and 1 or 0, 1)"},
    {"shot", "B auto attack in melee range"},

    -- C
    {"run", "MadosQASecure('MoveBackwardStart()')"}, {"wait", 3.2},
    {"run", "MadosQASecure('MoveBackwardStop()') ShotMark()"}, {"wait", 6},
    {"run", "ShotState('C backed out')"},
    {"run", "ShotCheck('C auto shot running again', ShotAuto(), 1)"},
    {"run", "ShotCheck('C ranged swings', ShotSince(2) >= 1 and 1 or 0, 1)"},
    {"shot", "C auto shot again"},
    {"run", STOP}, {"wait", 9},
    {"run", "ShotState('stopped') ShotCheck('stopped: auto shot off', ShotAuto(), 0)"},

    -- D
    {"cvar", "rightClickAutoShot", "0"},
    {"run", TARGET}, {"wait", 1}, {"run", "ShotMark()"},
    {"run", RIGHT_CLICK}, {"wait", 5},
    {"run", "ShotState('D right-click option off')"},
    {"run", "ShotCheck('D no auto shot', ShotAuto(), 0)"},
    {"run", "ShotCheck('D no ranged swings', ShotSince(2), 0)"},
    {"run", STOP}, {"wait", 9},

    -- E
    {"cvar", "rightClickAutoShot", "1"}, {"cvar", "autoRangedCombat", "0"},
    {"run", TARGET}, {"wait", 1}, {"run", "ShotMark()"},
    {"run", RIGHT_CLICK}, {"wait", 5},
    {"run", "ShotState('E switch option off, at range')"},
    {"run", "ShotCheck('E auto shot running', ShotAuto(), 1)"},
    {"run", "ShotMark() MadosQASecure('MoveForwardStart()')"}, {"wait", 2.2},
    {"run", "MadosQASecure('MoveForwardStop()')"}, {"wait", 5},
    {"run", "ShotState('E switch option off, in melee range')"},
    {"run", "ShotCheck('E no melee swings', ShotSince(0), 0)"},
    {"run", STOP}, {"wait", 2},

    {"cvar", "autoRangedCombat", "1"}, {"cvar", "showSwingTimer", "0"},
    {"wait", 1},
    {"quit"},
}
