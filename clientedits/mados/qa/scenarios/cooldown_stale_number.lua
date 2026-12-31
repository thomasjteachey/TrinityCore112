-- "Show Numbers for Cooldowns": a number that ran out must not come back during a global cooldown
-- (2026-12-31: every trap and shot said "1" whenever anything set off the global cooldown). Any
-- character, any place. The cooldowns are put on the action buttons' own frames, so nothing is cast.
-- Button 1's cooldown runs out ("1"), button 2's is taken away early ("5" or so), button 3 never had one.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local function Log(text) table.insert(MadosSelfTestLog, "CN " .. text) end
seterrorhandler(function(message) Log("CHECK FAIL lua error " .. tostring(message)) end)

function CNCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end
function CNFrame(index)
    return _G[(BonusActionBarFrame:IsShown() and "BonusActionButton" or "ActionButton") .. index .. "Cooldown"]
end
function CNStart(index, seconds) CooldownFrame_SetTimer(CNFrame(index), GetTime(), seconds, 1) end
function CNGlobal() for index = 1, 3 do CNStart(index, 1.5) end end
-- what is on screen: IsVisible, since IsShown is only the flag
function CNNumber(index)
    local cooldown = CNFrame(index)
    local text = cooldown:IsVisible() and cooldown:GetCountdownFontString()
    return text and text:IsVisible() and text:GetText() or nil
end
function CNNone(when)
    for index = 1, 3 do
        CNCheck(when .. ": button " .. index .. " sweeps", CNFrame(index):IsVisible() and true or false, true)
        CNCheck(when .. ": button " .. index .. " has no number", CNNumber(index), nil)
    end
end

MadosSelfTestScenario = {
    {"wait", 8},
    {"cvar", "countdownForCooldowns", "1"},
    {"run", "CNGlobal()"}, {"wait", 0.5},
    {"run", "CNNone('global cooldown before any other')"}, {"wait", 3},
    {"run", "CNStart(1, 3) CNStart(2, 6)"}, {"wait", 0.5},
    {"run", "CNCheck('real cooldown: 3 on button 1', CNNumber(1), '3') CNCheck('real cooldown: 6 on button 2', CNNumber(2), '6')"},
    {"wait", 0.8},
    {"run", "CNFrame(2):Hide()"}, {"wait", 4},
    {"run", "CNCheck('button 1 has run out', CNFrame(1):IsVisible() and true or false, false)"},
    {"run", "CNGlobal()"}, {"wait", 0.4},
    {"run", "CNNone('global cooldown after them')"},
    {"shot", "global cooldown after real ones: no numbers"}, {"wait", 2},
    {"run", "CNStart(1, 4)"}, {"wait", 0.5},
    {"run", "CNCheck('next real cooldown: 4 on button 1', CNNumber(1), '4')"},
    {"shot", "a real cooldown still has its number"}, {"wait", 4},
    {"run", "CNGlobal()"}, {"wait", 0.4},
    {"run", "CNNone('global cooldown a second time')"},
    {"quit"},
}
