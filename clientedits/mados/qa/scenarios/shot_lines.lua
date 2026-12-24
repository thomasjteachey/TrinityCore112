-- The hunter's shot lines on the Ranged swing bar. Run after auto_shot_clip_setup.sql has made
-- Madoshunt level 60 with Multi-Shot:
--   -Character Madoshunt -Place '1770.4,346.6,-62.2,6.09'
-- Logs where the two lines sit against what the weapon speed says, takes a screenshot at 14 yd
-- and one from further back (the lines must not move), and reads the Ranged bar's Edit Mode
-- settings.
local DUMMY = "Expert's Training Dummy"

local function Log(text)
    table.insert(MadosSelfTestLog, "LINES " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function LinesCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local function Share(line)
    local bar = SwingTimerRangedFrame.StatusBar
    if not line:IsShown() then return nil end
    return (line:GetLeft() + line:GetWidth() / 2 - bar:GetLeft()) / bar:GetWidth()
end

function LinesState(tag)
    local frame = SwingTimerRangedFrame
    local weaponSpeed = CenturionSwingTimer_GetRangedWeaponSpeed()
    local swing = UnitRangedDamage("player")
    local aim = swing * 0.5 / weaponSpeed
    local multi = aim + 0.5
    local auto, multiShare = Share(frame.AutoShotLine), Share(frame.MultiShotLine)
    Log(("%s: weapon %.2f, swing %.3f; Auto Shot line %s (aim %.3f s -> %.3f), Multi-Shot line %s (%.3f s -> %.3f)"):format(
        tag, weaponSpeed, swing,
        auto and ("%.3f"):format(auto) or "hidden", aim, 1 - aim / swing,
        multiShare and ("%.3f"):format(multiShare) or "hidden", multi, math.max(0, 1 - multi / swing)))
    LinesCheck(tag .. ": Auto Shot line placed", auto and math.abs(auto - (1 - aim / swing)) < 0.01 and 1 or 0, 1)
    LinesCheck(tag .. ": Multi-Shot line placed", multiShare and math.abs(multiShare - math.max(0, 1 - multi / swing)) < 0.01 and 1 or 0, 1)
end

function LinesEditMode()
    for _, overlay in ipairs({ CenturionEditModeOverlays:GetChildren() }) do
        if overlay.sys and overlay.sys.key == "SwingTimerRanged" then
            local labels = {}
            for _, setting in ipairs(overlay.sys.settings) do labels[#labels + 1] = setting.label end
            Log("Ranged settings: " .. table.concat(labels, ", "))
            LinesCheck("Show Shot Lines is the box before Visibility", labels[#labels - 1], "Show Shot Lines")
            return
        end
    end
    Log("CHECK FAIL no Edit Mode box for the Ranged bar")
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "showSwingTimer", "1"}, {"cvar", "rightClickAutoShot", "1"}, {"cvar", "autoRangedCombat", "1"},
    {"wait", 1},
    {"run", "LinesCheck('lines hidden without a target? no: shown, hunter', SwingTimerRangedFrame.AutoShotLine:IsShown() and 1 or 0, 1)"},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 1},
    {"run", "MadosQASecure([[InteractUnit('target')]])"}, {"wait", 4.3},
    {"run", "LinesState('14 yd')"},
    {"shot", "lines at 14 yd"},
    {"run", "MadosQASecure('MoveBackwardStart()')"}, {"wait", 3.4},
    {"run", "MadosQASecure('MoveBackwardStop()')"}, {"wait", 3.2},
    {"run", "LinesState('further back')"},
    {"shot", "lines further back"},
    {"run", "MadosQASecure('StopAttack() ClearTarget()')"}, {"wait", 9},
    {"run", "LinesState('no target')"},
    {"run", "CenturionEditMode_Open()"}, {"wait", 2},
    {"run", "LinesEditMode()"},
    {"shot", "edit mode"},
    {"run", "SlashCmdList.CENTURIONEDITMODE()"}, {"wait", 1},
    {"cvar", "showSwingTimer", "0"},
    {"wait", 1},
    {"quit"},
}
