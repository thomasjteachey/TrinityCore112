-- WoW Forever's loss-of-control alert on the warrior. Run with
--   -Sql scenarios\button_visuals_loc_setup.sql -Place '1781.2,344.5,-62.2,6.09' -Map 0
-- The setup logs the warrior in stunned (Hammer of Justice, 75 s) and rooted (Improved Hamstring,
-- 5 minutes). The server sends nothing about loss of control: the client works it out from the
-- player's auras.
-- A  stunned: the alert (icon, "Stunned", the time left), the red sweep on the action buttons,
--    C_LossOfControl's data, the lossOfControl cvar
-- B  the stun runs out: the root takes over, and a root blocks no ability, so no red sweep
-- C  the per-kind cvars: 1 = a short alert only, 0 = not shown at all
-- D  Edit Mode: the box with a stand-in alert, and no box while the option is off
-- The art comes from a loose folder (build_button_visuals_art.py --qa). The root outlasts the run:
-- button_visuals_alerts_setup.sql (or deleting spells 853 and 23694 from character_aura) clears it.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local ART = "Interface\\AddOns\\MadosButtonVisualsArt\\"
local HEROIC_STRIKE, SLAM = 74, 76   -- action slots: Battle Stance buttons 2 and 4

local function Log(text)
    table.insert(MadosSelfTestLog, "BV " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function BVCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

function BVButton(action)
    for _, prefix in ipairs({ "BonusActionButton", "ActionButton" }) do
        for index = 1, 12 do
            local button = _G[prefix .. index]
            if button and button.action == action and button:IsVisible() then return button end
        end
    end
end

-- everything C_LossOfControl holds, into the log
function BVDump(label)
    local count = C_LossOfControl.GetActiveLossOfControlDataCount()
    Log(("%s: %d active"):format(label, count))
    for index = 1, count do
        local data = C_LossOfControl.GetActiveLossOfControlData(index)
        Log(("  %d %s spell %s '%s' icon %s, %.1f of %.1f s left, priority %s, display %s, school %s"):format(index, tostring(data.locType),
            tostring(data.spellID), tostring(data.displayText), tostring(data.iconTexture), data.timeRemaining or -1, data.duration or -1,
            tostring(data.priority), tostring(data.displayType), tostring(data.lockoutSchool)))
    end
end

function BVFirst(field)
    local data = C_LossOfControl.GetActiveLossOfControlData(1)
    return data and data[field]
end

-- what the alert shows: "name / time", or nil when it is not up
function BVAlert()
    local frame = LossOfControlFrame
    if not frame:IsVisible() then return nil end
    return frame.AbilityName:GetText()
end

function BVAlertTime()
    local timeLeft = LossOfControlFrame.TimeLeft
    return LossOfControlFrame:IsVisible() and timeLeft:IsVisible() and tonumber(timeLeft.NumberText:GetText()) or nil
end

-- the red sweep on a button: seconds left on it, 0 when there is none
function BVSweep(action)
    local button = BVButton(action)
    local cooldown = button and button.lossOfControlCooldown
    if not cooldown or not cooldown:IsVisible() then return 0 end
    return cooldown:GetCooldownDuration() / 1000
end

function BVSetup()
    Log(("level %s %s, MovieSubtitleFont %s, alert at %.0f,%.0f of %.0fx%.0f"):format(tostring(UnitLevel("player")), tostring(select(2, UnitClass("player"))),
        tostring(MovieSubtitleFont ~= nil), LossOfControlFrame:GetLeft() or -1, LossOfControlFrame:GetTop() or -1, UIParent:GetWidth(), UIParent:GetHeight()))
    BVCheck("setup: Heroic Strike is on its button", BVButton(HEROIC_STRIKE) ~= nil, true)
    BVCheck("setup: stunned", (UnitDebuff("player", "Hammer of Justice")) ~= nil, true)
    BVCheck("setup: rooted", (UnitDebuff("player", "Improved Hamstring")) ~= nil, true)
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "lossOfControl", "1"}, {"cvar", "lossOfControlFull", "2"}, {"cvar", "lossOfControlRoot", "2"},
    {"cvar", "countdownForCooldowns", "0"},
    {"run", "BVSetup()"}, {"wait", 1},
    -- Without the art (the harness client has no patch with it) the sweeps keep the stock edge.
    -- A missing texture is solid green: no button and no icon may be green in either picture.
    {"shot", "A stunned, art missing"},
    {"run", "CenturionButtonVisuals.SetMedia([[" .. ART .. "]])"}, {"wait", 1},

    -- A: stunned
    {"run", "BVDump('A stunned and rooted')"},
    {"run", "BVCheck('A two losses of control', C_LossOfControl.GetActiveLossOfControlDataCount(), 2)"},
    {"run", "BVCheck('A the stun comes first', BVFirst('locType') .. ' ' .. BVFirst('spellID'), 'STUN 853')"},
    {"run", "BVCheck('A its text', BVFirst('displayText'), 'Stunned')"},
    {"run", "BVCheck('A it has time left', BVFirst('timeRemaining') > 5 and BVFirst('timeRemaining') < 75, true)"},
    {"run", "BVCheck('A the root is second', C_LossOfControl.GetActiveLossOfControlData(2).locType, 'ROOT')"},
    {"run", "BVCheck('A the alert says', BVAlert(), 'Stunned')"},
    {"run", "BVCheck('A the alert counts down', math.abs((BVAlertTime() or 0) - BVFirst('timeRemaining')) < 1.5, true)"},
    {"run", "BVCheck('A red sweep on Heroic Strike, the length of the stun', math.abs(BVSweep(74) - BVFirst('duration')) < 1.5, true)"},
    {"run", "BVCheck('A red sweep on Slam', BVSweep(76) > 0, true)"},
    {"run", "local info = C_ActionBar.GetActionLossOfControlCooldownInfo(74) BVCheck('A C_ActionBar reports it', tostring(info.isActive) .. ' ' .. tostring(info.shouldReplaceNormalCooldown), 'true true')"},
    {"run", "BVCheck('A C_Spell reports it', C_Spell.GetSpellLossOfControlCooldownInfo(78).isActive, true)"},
    {"shot", "A stunned"},
    {"cvar", "lossOfControl", "0"}, {"wait", 0.6},
    {"run", "BVCheck('A option off: no alert', BVAlert(), nil)"},
    {"shot", "A option off"},
    {"cvar", "lossOfControl", "1"}, {"wait", 0.6},
    {"run", "BVCheck('A option on again: the alert is back', BVAlert(), 'Stunned')"},

    -- B: the stun runs out and the root takes over
    {"wait", 62},
    {"run", "BVDump('B stun over')"},
    {"run", "BVCheck('B the stun is gone', (UnitDebuff('player', 'Hammer of Justice')), nil)"},
    {"run", "BVCheck('B one loss of control', C_LossOfControl.GetActiveLossOfControlDataCount(), 1)"},
    {"run", "BVCheck('B it is the root', BVFirst('locType') .. ' ' .. BVFirst('spellID'), 'ROOT 23694')"},
    {"run", "BVCheck('B the alert says', BVAlert(), 'Rooted')"},
    {"run", "BVCheck('B a root blocks no ability: no red sweep', BVSweep(74), 0)"},
    {"run", "BVCheck('B C_ActionBar agrees', C_ActionBar.GetActionLossOfControlCooldownInfo(74).isActive, false)"},
    {"shot", "B rooted"},

    -- C: the per-kind cvars
    {"cvar", "lossOfControlRoot", "1"}, {"wait", 0.8},
    {"run", "BVCheck('C alert only: display type 1', BVFirst('displayType'), 1)"},
    {"run", "BVCheck('C alert only: nothing stays up', BVAlert(), nil)"},
    {"cvar", "lossOfControlRoot", "0"}, {"wait", 0.8},
    {"run", "BVCheck('C off: not listed', C_LossOfControl.GetActiveLossOfControlDataCount(), 0)"},
    {"run", "BVCheck('C off: no alert', BVAlert(), nil)"},

    -- D: Edit Mode (nothing real to show: roots are still off)
    {"run", "CenturionEditMode_Open()"}, {"wait", 1.5},
    {"run", "BVCheck('D Edit Mode: the stand-in alert', BVAlert(), 'Stunned')"},
    {"run", "BVCheck('D Edit Mode: its time', LossOfControlFrame.TimeLeft.NumberText:GetText(), '67')"},
    {"shot", "D Edit Mode"},
    {"run", "SlashCmdList.CENTURIONEDITMODE()"}, {"wait", 1},
    {"run", "BVCheck('D Edit Mode closed: no alert', BVAlert(), nil)"},
    {"cvar", "lossOfControl", "0"}, {"wait", 0.6},
    {"run", "CenturionEditMode_Open()"}, {"wait", 1.5},
    {"run", "BVCheck('D option off: no box in Edit Mode', BVAlert(), nil)"},
    {"shot", "D Edit Mode with the option off"},
    {"run", "SlashCmdList.CENTURIONEDITMODE()"}, {"wait", 1},
    {"cvar", "lossOfControl", "1"}, {"cvar", "lossOfControlRoot", "2"}, {"wait", 1},
    {"run", "BVCheck('D everything back: rooted alert', BVAlert(), 'Rooted')"},

    {"wait", 1},
    {"quit"},
}
