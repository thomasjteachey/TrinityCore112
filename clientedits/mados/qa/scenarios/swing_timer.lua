-- Swing timer on the warrior. Run with
--   -Place '1781.2,344.5,-62.2,6.09'   (Undercity War Quarter, 3 yd in front of the Expert's Training Dummy)
-- The scenario turns the bars on, attacks the dummy and logs every PLAYER_SWING and
-- PLAYER_SWING_RANGE_UPDATE it gets, then opens Edit Mode and the two option pages.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict; the screenshots show the art.
local DUMMY = "Expert's Training Dummy"

local function Log(text)
    table.insert(MadosSelfTestLog, "SWING " .. text)
end

function SwingCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local swings, ranges = { [0] = 0, [1] = 0, [2] = 0 }, 0
local listener = CreateFrame("Frame")
listener:RegisterEvent("PLAYER_SWING")
listener:RegisterEvent("PLAYER_SWING_RANGE_UPDATE")
listener:SetScript("OnEvent", function(_, event, a, b, c)
    if event == "PLAYER_SWING" then
        swings[b] = (swings[b] or 0) + 1
        Log(("%.2f PLAYER_SWING duration %.2f type %s"):format(GetTime(), a, tostring(b)))
    else
        ranges = ranges + 1
        Log(("%.2f PLAYER_SWING_RANGE_UPDATE type %s inRange %s checks %s"):format(GetTime(), tostring(a), tostring(b), tostring(c)))
    end
end)

function SwingCount(kind)
    return swings[kind] or 0
end

function SwingBars(tag)
    local parts = {}
    for _, name in ipairs({ "SwingTimerMainHandFrame", "SwingTimerOffHandFrame", "SwingTimerRangedFrame" }) do
        local frame = _G[name]
        if not frame then
            parts[#parts + 1] = name .. " missing"
        else
            parts[#parts + 1] = ("%s %s %dx%d a%.1f v%.2f"):format(name, frame:IsShown() and "shown" or "hidden",
                frame:GetWidth(), frame:GetHeight(), frame:GetAlpha(), frame.GetValue and frame:GetValue() or -1)
        end
    end
    Log(tag .. ": " .. table.concat(parts, "; "))
end

function SwingState(tag)
    Log(("%s: target %s, combat %s, swings mh %d oh %d ranged %d, range events %d, autoshot %s"):format(tag,
        tostring(UnitName("target")), tostring(UnitAffectingCombat("player")), swings[0], swings[1], swings[2], ranges,
        tostring(IsAutoRepeatSpell("Auto Shot"))))
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "SwingCheck('script functions', type(CenturionSwingTimer_EnableRangeCheck), 'function')"},
    {"run", "SwingCheck('manager frame', type(SwingTimerManagerFrame), 'table')"},
    {"cvar", "showSwingTimer", "0"}, {"wait", 1},
    {"run", "SwingBars('off')"},
    {"run", "SwingCheck('main hand hidden while off', SwingTimerMainHandFrame:IsShown() and 1 or 0, 0)"},
    {"cvar", "showSwingTimer", "1"}, {"wait", 1},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 1},
    {"run", "SwingState('targeted')"},
    {"run", "SwingCheck('target', UnitName('target'), \"" .. DUMMY .. "\")"},
    {"run", "MadosQASecure('AttackTarget()')"}, {"wait", 4.5},
    {"run", "SwingState('attacking') SwingBars('attacking')"},
    {"run", "SwingCheck('main hand swings seen', SwingCount(0) >= 1 and 1 or 0, 1)"},
    {"run", "SwingCheck('main hand shown', SwingTimerMainHandFrame:IsShown() and 1 or 0, 1)"},
    {"shot", "swing bar while attacking"},
    {"wait", 1.3}, {"shot", "swing bar, a little later"},
    -- Edit Mode refuses to open in combat
    {"run", "MadosQASecure('StopAttack() ClearTarget()')"}, {"wait", 9},
    {"run", "SwingCheck('out of combat', UnitAffectingCombat('player') and 1 or 0, 0)"},
    {"run", "CenturionEditMode_Open()"}, {"wait", 2},
    {"run", "SwingBars('edit mode')"},
    {"run", "SwingCheck('ranged bar shown in edit mode', SwingTimerRangedFrame:IsShown() and 1 or 0, 1)"},
    {"shot", "edit mode"},
    {"run", "SlashCmdList.CENTURIONEDITMODE()"}, {"wait", 1},
    {"run", "SwingBars('after edit mode')"},
    {"run", "InterfaceOptionsFrame_OpenToCategory(CenturionOptionsPanel)"}, {"wait", 2},
    {"shot", "Centurion options"},
    {"run", "InterfaceOptionsFrame_OpenToCategory(CenturionControlOptionsPanel)"}, {"wait", 2},
    {"shot", "Centurion controls options"},
    {"run", "SwingCheck('right-click box', CenturionRightClickAutoShotCheck and CenturionRightClickAutoShotCheck:GetChecked() and 1 or 0, 1)"},
    {"run", "SwingCheck('auto switch box', CenturionAutoRangedCombatCheck and CenturionAutoRangedCombatCheck:GetChecked() and 1 or 0, 1)"},
    {"run", "SwingCheck('swing timer box', CenturionSwingTimerCheck and CenturionSwingTimerCheck:GetChecked() and 1 or 0, 1)"},
    {"cvar", "showSwingTimer", "0"},
    {"wait", 1},
    {"quit"},
}
