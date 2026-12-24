-- WoW Forever's cooldown numbers and spell alerts on the warrior. Run with
--   -Sql scenarios\button_visuals_alerts_setup.sql -Place '1781.2,344.5,-62.2,6.09' -Map 0
-- (Undercity War Quarter). The setup puts Slam, Bloodrage and Berserker Rage on Battle Stance
-- buttons 4-6, leaves Bloodrage about 5 minutes and Berserker Rage about 40 seconds of cooldown,
-- and puts the Slam! proc aura (46916) on the warrior for 48 seconds.
-- A  cooldown numbers: off by default, "Show Numbers for Cooldowns" draws minutes and seconds on
--    the action buttons, never in the spellbook
-- B  spell alert: Centurion has no Slam! proc, so the client ships no row for it and the scenario
--    registers one for Slam!: the picture left and right of the character, the glow on Slam's
--    button, the opacity setting, the on/off cvar, and both going away with the aura
-- C  the options pages
-- The art comes from a loose folder (build_button_visuals_art.py --qa): the harness client cannot
-- take a patch archive. "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local ART = "Interface\\AddOns\\MadosButtonVisualsArt\\"
local SLAM, BLOODRAGE, BERSERKER_RAGE = 76, 77, 78   -- action slots: Battle Stance buttons 4, 5, 6

local function Log(text)
    table.insert(MadosSelfTestLog, "BV " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function BVCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

-- the button on screen that holds an action slot
function BVButton(action)
    for _, prefix in ipairs({ "BonusActionButton", "ActionButton" }) do
        for index = 1, 12 do
            local button = _G[prefix .. index]
            if button and button.action == action and button:IsVisible() then return button end
        end
    end
end

-- the number a cooldown frame is drawing, nil when it draws none
local function Number(cooldown)
    local text = cooldown and cooldown:IsVisible() and cooldown:GetCountdownFontString()
    if text and text:IsShown() then return text:GetText() end
end
function BVNumber(action)
    local button = BVButton(action)
    return Number(button and _G[button:GetName() .. "Cooldown"])
end
-- "minutes", "seconds" or the text itself
function BVKind(action)
    local text = BVNumber(action)
    if not text then return nil end
    if text:match("^%d+m$") then return "minutes" end
    if text:match("^%d+$") then return "seconds" end
    return text
end

function BVSetup()
    CenturionButtonVisuals.SetMedia(ART)
    Log(("level %s %s, form %s, MovieSubtitleFont %s"):format(tostring(UnitLevel("player")), tostring(select(2, UnitClass("player"))),
        tostring(GetShapeshiftForm()), tostring(MovieSubtitleFont ~= nil)))
    for _, action in ipairs({ SLAM, BLOODRAGE, BERSERKER_RAGE }) do
        local button = BVButton(action)
        local kind, id = GetActionInfo(action)
        local start, duration = GetActionCooldown(action)
        Log(("action %d: %s %s on %s, cooldown %.0f of %.0f s"):format(action, tostring(kind), tostring(id), tostring(button and button:GetName()),
            duration > 0 and start + duration - GetTime() or 0, duration))
    end
    BVCheck("setup: Slam is on its button", BVButton(SLAM) ~= nil, true)
    BVCheck("setup: the Slam! aura is on", (UnitBuff("player", "Slam!")) ~= nil, true)
    BVCheck("setup: script functions", type(CenturionSpellAlert_AddOverlay) .. type(CenturionLossOfControl_GetData), "functionfunction")
end

function BVDefaults()
    for _, pair in ipairs({ { "countdownForCooldowns", "0" }, { "displaySpellActivationOverlays", "1" }, { "spellActivationOverlayOpacity", "0.65" },
        { "lossOfControl", "1" }, { "lossOfControlFull", "2" }, { "lossOfControlSilence", "2" }, { "lossOfControlInterrupt", "2" },
        { "lossOfControlDisarm", "2" }, { "lossOfControlRoot", "2" } }) do
        BVCheck("default " .. pair[1], GetCVarDefault(pair[1]), pair[2])
    end
end

-- how many spell alert pictures are up, and how many of them are fully in
function BVOverlays()
    local count, steady = 0, 0
    for _, overlay in ipairs(CenturionButtonVisuals.SpellAlerts.overlays) do
        if overlay:IsShown() then
            count = count + 1
            if overlay.state == "pulse" then steady = steady + 1 end
        end
    end
    return count, steady
end

function BVGlow(action)
    local button = BVButton(action)
    return button ~= nil and ActionButtonSpellAlertManager:HasAlert(button) and button.SpellActivationAlert:IsVisible() == 1
end

function BVSpellbookNumbers()
    local shown, hidden = 0, 0
    for index = 1, 12 do
        local cooldown = _G["SpellButton" .. index .. "Cooldown"]
        if cooldown then
            if cooldown:GetHideCountdownNumbers() then hidden = hidden + 1 end
            if Number(cooldown) then shown = shown + 1 end
        end
    end
    return shown, hidden
end

function BVOption(name)
    local control = _G[name]
    if not control then
        Log("option " .. name .. " is missing")
        return
    end
    local text = _G[name .. "Text"]
    Log(("option %s '%s' on %s, visible %s, at %.0f,%.0f"):format(name, tostring(text and text:GetText()), tostring(control:GetParent():GetName()),
        tostring(control:IsVisible()), control:GetLeft() or -1, control:GetTop() or -1))
    return control
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "BVDefaults()"},
    {"cvar", "countdownForCooldowns", "0"}, {"cvar", "displaySpellActivationOverlays", "1"},
    {"cvar", "spellActivationOverlayOpacity", "0.65"}, {"cvar", "lossOfControl", "1"},
    {"zoom", 6},
    {"run", "BVSetup()"}, {"wait", 1},

    -- A: cooldown numbers
    {"run", "BVCheck('A off: no number on Bloodrage', BVNumber(77), nil)"},
    {"run", "BVCheck('A off: the cooldown still sweeps', (select(2, GetActionCooldown(77))) > 60, true)"},
    {"shot", "A numbers off"},
    {"cvar", "countdownForCooldowns", "1"}, {"wait", 0.5},
    {"run", "BVCheck('A on: minutes on Bloodrage', BVKind(77), 'minutes')"},
    {"run", "BVCheck('A on: seconds on Berserker Rage', BVKind(78), 'seconds')"},
    {"run", "BVCheck('A on: nothing on a button with no cooldown', BVNumber(76), nil)"},
    {"run", "BVLog = BVNumber(77) .. ' / ' .. BVNumber(78)"},
    {"run", "table.insert(MadosSelfTestLog, 'BV numbers drawn: ' .. BVLog)"},
    {"shot", "A numbers on"},
    {"run", "ToggleSpellBook(BOOKTYPE_SPELL)"}, {"wait", 1},
    {"run", "local shown, hidden = BVSpellbookNumbers() BVCheck('A spellbook: no numbers drawn', shown, 0) BVCheck('A spellbook: all 12 set to hide them', hidden, 12)"},
    {"shot", "A spellbook has no numbers"},
    {"run", "ToggleSpellBook(BOOKTYPE_SPELL)"}, {"wait", 0.5},

    -- B: spell alert
    {"run", "BVCheck('B no rows: nothing is alerted', C_SpellActivationOverlay.IsSpellOverlayed(1464), false)"},
    {"run", "BVCheck('B no rows: no glow', BVGlow(76), false)"},
    -- Slam! alerts left and right of the character and lights spells of class set 4, mask 0x200000 (Slam)
    {"run", "CenturionSpellAlert_SetOverlays({ { 46916, 'TestOverlay.tga', 9, 1, 255, 255, 255, 4, 0x200000, 0, 0 } })"},
    {"wait", 0.35},
    {"shot", "B alert appearing"},
    {"wait", 1},
    {"run", "BVCheck('B Slam is alerted', C_SpellActivationOverlay.IsSpellOverlayed(1464), true)"},
    {"run", "BVCheck('B Heroic Strike is not', C_SpellActivationOverlay.IsSpellOverlayed(78), false)"},
    {"run", "BVCheck('B glow on the Slam button', BVGlow(76), true)"},
    {"run", "BVCheck('B no glow on Bloodrage', BVGlow(77), false)"},
    {"run", "BVCheck('B two pictures (left and right)', (BVOverlays()), 2)"},
    {"run", "BVCheck('B opacity 65%', math.floor(SpellActivationOverlayFrame:GetAlpha() * 100 + 0.5), 65)"},
    {"shot", "B alert and glow"},
    {"cvar", "spellActivationOverlayOpacity", "1"}, {"wait", 0.6},
    {"run", "BVCheck('B opacity 100%', math.floor(SpellActivationOverlayFrame:GetAlpha() * 100 + 0.5), 100)"},
    {"shot", "B alert at full opacity"},
    {"cvar", "spellActivationOverlayOpacity", "0.65"},
    {"cvar", "displaySpellActivationOverlays", "0"}, {"wait", 1},
    {"run", "BVCheck('B alerts off: no picture', (BVOverlays()), 0)"},
    {"run", "BVCheck('B alerts off: the button still glows', BVGlow(76), true)"},
    {"shot", "B alerts off"},
    {"cvar", "displaySpellActivationOverlays", "1"}, {"wait", 1},
    {"run", "BVCheck('B alerts on again: the pictures are back', (BVOverlays()), 2)"},
    -- the aura runs out (48 s after logging in, about 36 s into the scenario)
    {"wait", 17},
    {"run", "BVCheck('B aura gone', (UnitBuff('player', 'Slam!')), nil)"},
    {"run", "BVCheck('B aura gone: no picture', (BVOverlays()), 0)"},
    {"run", "BVCheck('B aura gone: no glow', BVGlow(76), false)"},
    {"run", "BVCheck('B aura gone: Slam is not alerted', C_SpellActivationOverlay.IsSpellOverlayed(1464), false)"},
    {"shot", "B aura gone"},

    -- C: the options
    {"run", "InterfaceOptionsFrame_OpenToCategory(InterfaceOptionsActionBarsPanel)"}, {"wait", 1},
    {"run", "local check = BVOption('CenturionCountdownForCooldownsCheck') BVCheck('C numbers box is ticked', check and check:GetChecked(), 1)"},
    {"shot", "C Action Bars options"},
    {"run", "CenturionCountdownForCooldownsCheck:Click()"}, {"wait", 0.5},
    {"run", "BVCheck('C unticking turns the cvar off', GetCVar('countdownForCooldowns'), '0')"},
    {"run", "CenturionCountdownForCooldownsCheck:Click()"},
    {"run", "BVCheck('C ticking turns it on', GetCVar('countdownForCooldowns'), '1')"},
    {"run", "InterfaceOptionsFrame_OpenToCategory(InterfaceOptionsCombatPanel)"}, {"wait", 1},
    {"run", "local check = BVOption('CenturionLossOfControlCheck') BVCheck('C loss of control box is ticked', check and check:GetChecked(), 1)"},
    {"run", "local slider = BVOption('CenturionSpellAlertOpacitySlider') BVCheck('C slider at 65%', slider and math.floor(slider:GetValue() * 100 + 0.5), 65)"},
    {"shot", "C Combat options"},
    {"run", "CenturionSpellAlertOpacitySlider:SetValue(0)"},
    {"run", "BVCheck('C slider at 0 turns alerts off', GetCVar('displaySpellActivationOverlays'), '0')"},
    {"run", "CenturionSpellAlertOpacitySlider:SetValue(0.65)"},
    {"run", "BVCheck('C slider back up turns them on', GetCVar('displaySpellActivationOverlays') .. ' ' .. GetCVar('spellActivationOverlayOpacity'), '1 0.65')"},
    {"run", "CenturionLossOfControlCheck:Click()"},
    {"run", "BVCheck('C unticking loss of control', GetCVar('lossOfControl'), '0')"},
    {"run", "CenturionLossOfControlCheck:Click()"},
    {"run", "BVCheck('C ticking it again', GetCVar('lossOfControl'), '1')"},
    {"run", "InterfaceOptionsFrame:Hide()"},
    {"cvar", "countdownForCooldowns", "0"},

    {"wait", 1},
    {"quit"},
}
