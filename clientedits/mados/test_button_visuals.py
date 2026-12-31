"""Run python test_button_visuals.py <Mados source root> with lupa installed.

Claude BUTTONVISUALS: the Lua half of the cooldown numbers, spell alerts and loss-of-control alert
(WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionButtonVisuals.lua). The client half
(the events and the CenturionSpellAlert_* / CenturionLossOfControl_* functions) is stubbed here:
each check sends the events the client would send and looks at what the frames did.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

from build_button_visuals_art import OVERLAYS

MODULES = "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"

SETUP = r"""
    local function noop() end
    sounds, cvars, now = {}, {}, 100
    cvars.countdownForCooldowns, cvars.lossOfControl = "0", "1"
    cvars.displaySpellActivationOverlays, cvars.spellActivationOverlayOpacity = "1", "0.65"
    for _, k in ipairs({"Full", "Silence", "Interrupt", "Disarm", "Root"}) do cvars["lossOfControl"..k] = "2" end
    function GetCVar(k) return cvars[k] end
    function SetCVar(k, v) cvars[k] = tostring(v) end
    function PlaySoundFile(f) table.insert(sounds, f) end
    PlaySound = noop
    function GetTime() return now end
    strfind, tinsert, tremove = string.find, table.insert, table.remove

    local methods = {}
    local meta = {__index = function(t, k)
        local m = methods[k]
        if m then return m end
        -- any other setter just records its arguments, any other getter returns nil
        if type(k) == "string" and k:match("^Set") then
            return function(self, ...) self["_"..k] = {...} end
        end
    end}
    function methods:Show() if not self.shown then self.shown = true; if self.scripts.OnShow then self.scripts.OnShow(self) end end end
    function methods:Hide() if self.shown then self.shown = false; if self.scripts.OnHide then self.scripts.OnHide(self) end end end
    function methods:IsShown() return self.shown end
    function methods:IsVisible() return self.shown end
    function methods:SetScript(name, f) self.scripts[name] = f end
    function methods:HookScript(name, f)
        local old = self.scripts[name]
        self.scripts[name] = function(...) if old then old(...) end f(...) end
    end
    function methods:GetName() return self.name end
    function methods:GetParent() return self.parent end
    function methods:RegisterEvent(e) self.events[e] = true end
    function methods:UnregisterEvent(e) self.events[e] = nil end
    function methods:SetWidth(w) self.width = w end
    function methods:SetHeight(h) self.height = h end
    function methods:GetWidth() return self.width or 0 end
    function methods:GetHeight() return self.height or 0 end
    function methods:SetAlpha(a) self.alpha = a end
    function methods:GetAlpha() return self.alpha end
    function methods:SetText(t) self.text = t end
    function methods:GetText() return self.text end
    function methods:GetStringWidth() return 8 * #(self.text or "") end
    function methods:SetTexture(t) self.texture = t end
    function methods:SetTexCoord(...) self.coords = {...} end
    function methods:SetPoint(...) self.point = {...} end
    function methods:ClearAllPoints() self.point = nil end
    function methods:SetAllPoints() end
    function methods:GetFrameLevel() return self.level or 1 end
    function methods:SetFrameLevel(l) self.level = l end
    function methods:SetChecked(c) self.checked = c end
    function methods:GetChecked() return self.checked end
    function methods:SetMinMaxValues(lo, hi) self.lo, self.hi = lo, hi end
    function methods:SetValue(v) self.value_ = v; if self.scripts.OnValueChanged then self.scripts.OnValueChanged(self, v) end end
    function methods:CreateTexture() return CreateFrame("Texture") end
    function methods:CreateFontString() return CreateFrame("FontString") end
    -- the Cooldown frame's new methods
    function methods:SetCooldown(start, duration) self.cd = {start, duration}; self:Show() end
    function methods:Clear() self.cd = nil; self:Hide() end
    function methods:GetCooldownDuration() return self.cd and self.cd[2] * 1000 or 0 end
    function methods:SetHideCountdownNumbers(hide) self.numbersHidden = hide end

    frames = {}
    function CreateFrame(kind, name, parent)
        local f = setmetatable({kind = kind, name = name, parent = parent, scripts = {}, events = {}, shown = true}, meta)
        if name then
            _G[name] = f
            for _, part in ipairs({"Text", "Low", "High"}) do
                if kind == "CheckButton" or kind == "Slider" then _G[name..part] = CreateFrame("FontString") end
            end
        end
        table.insert(frames, f)
        return f
    end
    function CreateFont(name) local f = CreateFrame("Font", name); return f end
    UIParent = CreateFrame("Frame", "UIParent")

    function fire(event, ...)
        for _, f in ipairs(frames) do
            if f.events[event] and f.scripts.OnEvent then f.scripts.OnEvent(f, event, ...) end
        end
    end
    function tick(elapsed)
        now = now + elapsed
        for _, f in ipairs(frames) do
            if f.shown and f.scripts.OnUpdate then f.scripts.OnUpdate(f, elapsed) end
        end
    end
    function run(seconds) for i = 1, math.floor(seconds / 0.02 + 0.5) do tick(0.02) end end

    hooks = {}
    function hooksecurefunc(name, f)
        local old = _G[name]
        _G[name] = function(...) old(...); f(...) end
    end

    -- stock UI the module touches
    for _, bar in ipairs({"ActionButton", "MultiBarBottomLeftButton"}) do
        for i = 1, 12 do
            local b = CreateFrame("CheckButton", bar..i, UIParent)
            b.width, b.height, b.action = 36, 36, (bar == "ActionButton" and 0 or 60) + i
            CreateFrame("Cooldown", bar..i.."Cooldown", b)
        end
    end
    for i = 1, 12 do CreateFrame("Cooldown", "SpellButton"..i.."Cooldown") end
    TargetFrame = CreateFrame("Frame", "TargetFrame")
    CreateFrame("Frame", "TargetFrameDebuff1"); CreateFrame("Cooldown", "TargetFrameDebuff1Cooldown")
    function TargetFrame_UpdateAuras() end
    actionCooldowns = {}       -- action -> {start, duration, enable}
    function GetActionCooldown(action) return unpack(actionCooldowns[action] or {0, 0, 1}) end
    function ActionButton_UpdateCooldown(self)
        local start, duration, enable = GetActionCooldown(self.action)
        local cd = _G[self:GetName().."Cooldown"]
        if start > 0 and duration > 0 and enable > 0 then cd:SetCooldown(start, duration) else cd:Hide() end
    end
    function ActionButton_Update() end
    function GetSpellInfo(id) return "Spell"..id end
    function GetSpellCooldown() return 0, 0, 1 end
    InterfaceOptionsActionBarsPanel = CreateFrame("Frame", "InterfaceOptionsActionBarsPanel")
    CreateFrame("CheckButton", "InterfaceOptionsActionBarsPanelAlwaysShowActionBars")
    InterfaceOptionsCombatPanel = CreateFrame("Frame", "InterfaceOptionsCombatPanel")
    CreateFrame("CheckButton", "InterfaceOptionsCombatPanelTargetOfTarget")
    -- the options pages (Options.lua), as far as this module needs them
    CenturionOptions = { Open = function(page) CenturionOptions.opened = page end, Close = function() end }
    function CenturionOptions.Section(page, slot, heading)
        local section = CreateFrame("Frame", nil, page)
        section.Place = function(self, region) return region end
        section.Button = function(self, name, label, width, onClick)
            local button = CreateFrame("Button", name, page)
            button:SetScript("OnClick", onClick)
            return button
        end
        section.CVarCheck = function(self, name, cvar, label, tooltip, onChange)
            local check = CreateFrame("CheckButton", name, page)
            check.cvar = cvar
            return check
        end
        return section
    end

    -- the client half
    overlays, overlayed, actionSpells, refreshes = {}, {}, {}, {alerts = 0, loc = 0}
    function CenturionSpellAlert_AddOverlay(...) table.insert(overlays, {...}) end
    function CenturionSpellAlert_ClearOverlays() overlays = {} end
    function CenturionSpellAlert_Refresh() refreshes.alerts = refreshes.alerts + 1 end
    function CenturionSpellAlert_IsSpellOverlayed(id) return overlayed[id] == true end
    function CenturionSpellAlert_GetActionSpell(action) return actionSpells[action] end
    loc, locCooldowns = {}, {}  -- loc: list of data rows; locCooldowns: action -> {start, duration}
    function CenturionLossOfControl_GetCount() return #loc end
    function CenturionLossOfControl_GetData(index)
        local d = loc[index]
        if not d then return nil end
        local remaining = d.duration and math.max(0, d.start + d.duration - now) or nil
        return d.type, d.spell, d.text, d.icon, d.start, remaining, d.duration, d.school or 0, d.priority or 5, d.display or 2, 1
    end
    function CenturionLossOfControl_GetSpellCooldown() end
    function CenturionLossOfControl_GetActionCooldown(action) return unpack(locCooldowns[action] or {}) end
    function CenturionLossOfControl_Refresh() refreshes.loc = refreshes.loc + 1 end

    edit = {}
    function CenturionEditMode_RegisterSystem(def) edit[def.key] = def; return def end
    function CenturionEditMode_Refresh() end
"""

CHECK = r"""
    local BV = CenturionButtonVisuals
    local function near(a, b) return math.abs(a - b) < 1e-6 end
    assert(BV, "the module did not load")
    fire("PLAYER_LOGIN"); fire("PLAYER_ENTERING_WORLD")

    -- ---- the pieces of arithmetic ----
    local art = {"x.tga", 5, 6, 30, 80, 80, 512, 512}
    local l, r, t, b = BV.FlipbookCoords(art, 0)
    assert(l == 0 and near(r, 80 / 512) and t == 0 and near(b, 80 / 512))
    l, r, t, b = BV.FlipbookCoords(art, 7)             -- third cell of the second row
    assert(near(l, 160 / 512) and near(t, 80 / 512))
    l, r, t, b = BV.FlipbookCoords(art, 99)            -- never past the last frame
    assert(near(l, 320 / 512) and near(t, 400 / 512))
    assert(near(BV.PulseScale(0), 1) and near(BV.PulseScale(0.5), 1.08) and near(BV.PulseScale(1), 1))
    assert(BV.PulseScale(0.25) > 1 and near(BV.PulseScale(0.25), BV.PulseScale(0.75)))
    local lines, x, size = BV.IntroShape(0.11)         -- the far end of the overshoot
    assert(near(lines, 1.4) and near(x, -20) and near(size, 1.33))
    lines, x, size = BV.IntroShape(0.16)
    assert(near(lines, 1.2) and near(x, -10) and near(size, 1.165))
    assert(BV.IntroShape(0.22) == nil)
    assert(BV.TextHeight(22, 32, 0.1) == 32 and BV.TextHeight(22, 32, 0.15) == 27 and BV.TextHeight(22, 32, 0.3) == nil)
    assert(BV.TimeText(12.7) == "12" and BV.TimeText(9.94) == "9.9" and BV.TimeText(9.97) == nil and BV.TimeText(0.34) == "0.3")
    assert(BV.SchoolString(4) == "Fire" and BV.SchoolString(20) == "Frostfire" and BV.SchoolString(0) == "Unknown")
    assert(BV.SchoolString(4 + 64 + 1) == "Physical")  -- no name of its own: its lowest school
    assert(C_Spell.GetSchoolString(32) == "Shadow")

    -- ---- cooldown numbers: the font, and the frames that never show one ----
    assert(SystemFont_Shadow_Large_Outline and SystemFont_Shadow_Large_Outline._SetFont[2] == 16)
    assert(SpellButton1Cooldown.numbersHidden and SpellButton12Cooldown.numbersHidden)
    assert(not ActionButton1Cooldown.numbersHidden)
    TargetFrame_UpdateAuras(TargetFrame)
    assert(TargetFrameDebuff1Cooldown.numbersHidden)

    -- ---- options ----
    local check = CenturionCountdownForCooldownsCheck
    assert(check and CenturionCountdownForCooldownsCheckText.text == "Show Numbers for Cooldowns")
    InterfaceOptionsActionBarsPanel.scripts.OnShow()
    assert(not check.checked)
    check.checked = true; check.scripts.OnClick(check)
    assert(cvars.countdownForCooldowns == "1")
    assert(CenturionLossOfControlCheckText.text == "Loss of Control Alerts")
    local slider = CenturionSpellAlertOpacitySlider
    assert(CenturionSpellAlertOpacitySliderText.text == "Spell Alert Opacity" and slider.lo == 0 and slider.hi == 1)
    InterfaceOptionsCombatPanel.scripts.OnShow()
    assert(slider.value.text == "65%" and cvars.spellActivationOverlayOpacity == "0.65")
    slider:SetValue(0)
    assert(cvars.displaySpellActivationOverlays == "0" and slider.value.text == "0%")
    slider:SetValue(0.4)
    assert(cvars.displaySpellActivationOverlays == "1" and cvars.spellActivationOverlayOpacity == "0.40")
    assert(near(BV.SpellAlerts.alpha, 0.4))
    slider:SetValue(0.65)

    -- ---- spell alerts: the art ----
    local alerts = BV.SpellAlerts
    local function up(spell, place)
        for _, o in ipairs(alerts.overlays) do
            if o.state and (not spell or o.spellID == spell and o.location == place) then return o end
        end
    end
    assert(near(alerts.width, 204.8))
    CenturionSpellAlert_SetOverlays({ {59578, "art_of_war.tga", 9, 1, 255, 255, 255, 10, 0, 2, 0} })
    assert(#overlays == 1 and overlays[1][2] == "Interface\\Centurion\\ButtonVisuals\\Overlays\\art_of_war.tga")
    assert(overlays[1][8] == 10 and overlays[1][10] == 2)
    fire("SPELL_ACTIVATION_OVERLAY_SHOW", 59578, "tex", 9, 1.5, 255, 128, 0)   -- left and right
    local left, right = up(59578, 1), up(59578, 2)
    assert(left and right and left.shown and right.shown and #sounds == 2)
    assert(near(left.width, 102.4 * 1.5) and near(left.height, 204.8 * 1.5))
    assert(left.point[1] == "RIGHT" and left.point[3] == "LEFT" and right.point[1] == "LEFT" and right.point[3] == "RIGHT")
    assert(left.texture.coords[1] == 0 and right.texture.coords[1] == 1, "the right half is mirrored")
    assert(near(left.texture._SetVertexColor[2], 128 / 255) and left.alpha == 0)
    run(0.1); assert(left.alpha > 0.3 and left.alpha < 0.7)
    run(0.12); assert(left.alpha == 1 and left.state == "pulse")
    run(0.48); assert(left.texture.width > left.width * 1.07, "it breathes")
    fire("SPELL_ACTIVATION_OVERLAY_SHOW", 59578, "tex", 9, 1.5, 255, 128, 0)
    assert(#sounds == 2, "showing it again makes no second sound")
    fire("SPELL_ACTIVATION_OVERLAY_HIDE", 59578)
    assert(left.state == "out" and left.shown)
    run(0.14); assert(not left.shown and not up())
    fire("SPELL_ACTIVATION_OVERLAY_SHOW", 1, "tex", 6, 1, 255, 255, 255)       -- top right
    local corner = up(1, 6)
    assert(corner == left or corner == right, "a hidden overlay is used again")
    assert(near(corner.width, 102.4) and near(corner.height, 102.4) and corner.point[1] == "BOTTOMLEFT")
    fire("SPELL_ACTIVATION_OVERLAY_HIDE"); run(0.14)
    assert(not up(), "no spell: everything goes")
    -- switched off: nothing shows, and what shows goes
    fire("SPELL_ACTIVATION_OVERLAY_SHOW", 2, "tex", 0, 1, 255, 255, 255)
    cvars.displaySpellActivationOverlays = "0"; run(0.3)
    run(0.2); assert(not up())
    fire("SPELL_ACTIVATION_OVERLAY_SHOW", 2, "tex", 0, 1, 255, 255, 255)
    assert(not up())
    local before = refreshes.alerts
    cvars.displaySpellActivationOverlays = "1"; run(0.3)
    assert(refreshes.alerts == before + 1, "switched back on: the client is asked for what is active")

    -- ---- spell alerts: the glow ----
    actionSpells[3], actionSpells[63] = 879, 879
    fire("SPELL_ACTIVATION_OVERLAY_GLOW_SHOW", 879)
    local glow = ActionButton3.SpellActivationAlert
    assert(glow and glow.shown and MultiBarBottomLeftButton3.SpellActivationAlert.shown)
    assert(not ActionButton4.SpellActivationAlert and BV.ButtonAlerts:HasAlert(ActionButton3))
    assert(near(glow.width, 36 * 1.4) and near(glow.ProcStartFlipbook.width, 150 * 36 / 45))
    assert(glow.state == "start" and glow.ProcStartFlipbook.shown and not glow.ProcLoopFlipbook.shown)
    run(0.36); assert(glow.frame >= 14 and glow.frame <= 16, "half way through the burst")
    run(0.4); assert(glow.state == "loop" and glow.ProcLoopFlipbook.shown and not glow.ProcStartFlipbook.shown)
    fire("SPELL_ACTIVATION_OVERLAY_GLOW_HIDE", 879)
    assert(not glow.shown and not BV.ButtonAlerts:HasAlert(ActionButton3))
    -- a button whose spell changes picks the glow up or drops it
    overlayed[879] = true
    ActionButton_Update(ActionButton3); assert(glow.shown and glow.state == "start")
    actionSpells[3] = 635
    ActionButton_Update(ActionButton3); assert(not glow.shown)
    overlayed[879] = nil

    -- ---- loss of control: the alert ----
    local frame = BV.LossOfControl
    assert(not frame.shown and frame.width == 256 and frame.height == 58)
    assert(frame.Cooldown.numbersHidden and near(frame.Cooldown._SetSwipeColor[1], 0.17))
    local played = #sounds
    loc = { {type = "STUN", spell = 853, text = "STUN_MECHANIC", icon = "icon853", start = now, duration = 4} }
    fire("LOSS_OF_CONTROL_ADDED", "player", 1); fire("LOSS_OF_CONTROL_UPDATE", "player")
    assert(frame.shown and frame.AbilityName.text == "Stunned" and frame.Icon.texture == "icon853")
    assert(frame.TimeLeft.NumberText.text == "4.0" and #sounds == played + 1)
    assert(not frame.Cooldown.shown, "the sweep waits for the opening")
    tick(0.05); assert(frame.RedLineTop.width > 236 * 0.4 and frame.RedLineTop.width < 236 * 1.4)
    assert(frame.AbilityName._SetTextHeight[1] > 22)
    run(0.3)
    assert(frame.RedLineTop.width == 236 and frame.Icon.width == 48 and frame.AbilityName._SetTextHeight[1] == 22)
    assert(frame.Cooldown.shown and frame.Cooldown.cd[2] == 4)
    run(1); assert(frame.TimeLeft.NumberText.text == "2.7" or frame.TimeLeft.NumberText.text == "2.6")
    -- a longer one of the same kind takes over without a second opening
    loc = { {type = "STUN", spell = 1833, text = "STUN_MECHANIC", icon = "icon1833", start = now, duration = 12} }
    fire("LOSS_OF_CONTROL_UPDATE", "player")
    assert(frame.Icon.texture == "icon1833" and frame.TimeLeft.NumberText.text == "12" and frame.RedLineTop.width == 236)
    -- the whole interface hidden and shown again (Alt-Z): the alert is still there
    frame.scripts.OnHide(frame); tick(0.02)
    assert(frame.shown and frame.AbilityName.text == "Stunned" and frame.Cooldown.cd[2] == 12)
    loc = {}
    fire("LOSS_OF_CONTROL_UPDATE", "player"); assert(not frame.shown)
    -- an event for somebody else is nothing
    loc = { {type = "ROOT", spell = 122, text = "ROOT", icon = "i", start = now, duration = 8} }
    fire("LOSS_OF_CONTROL_ADDED", "target", 1); assert(not frame.shown)
    -- a school lockout names the school; a spell can have a name of its own
    loc = { {type = "SCHOOL_INTERRUPT", spell = 2139, text = "SCHOOL_INTERRUPT", icon = "i", start = now, duration = 8, school = 16} }
    fire("LOSS_OF_CONTROL_ADDED", "player", 1); assert(frame.AbilityName.text == "Frost Locked")
    loc = { {type = "STUN", spell = 33786, text = "BANISH", icon = "i", start = now, duration = 6} }
    fire("LOSS_OF_CONTROL_ADDED", "player", 1); assert(frame.AbilityName.text == "Cycloned")
    -- the lockout runs out with no event: the frame sees the list is empty and goes
    loc = {}; tick(0.02); assert(not frame.shown)
    -- a short alert (display type 1) shows its whole length, then fades by itself
    loc = { {type = "ROOT", spell = 122, text = "ROOT", icon = "i", start = now, duration = 8, display = 1, priority = 1} }
    fire("LOSS_OF_CONTROL_ADDED", "player", 1)
    assert(frame.shown and frame.AbilityName.text == "Rooted" and frame.TimeLeft.NumberText.text == "8.0")
    run(1.2); assert(frame.shown and frame.alpha < 1 and frame.alpha > 0)
    run(0.4); assert(not frame.shown)
    -- the option
    loc = { {type = "STUN", spell = 853, text = "STUN_MECHANIC", icon = "i", start = now, duration = 4} }
    cvars.lossOfControl = "0"; run(0.3)
    fire("LOSS_OF_CONTROL_ADDED", "player", 1); assert(not frame.shown)
    cvars.lossOfControl = "1"; run(0.3); assert(frame.shown, "switched on while stunned")
    loc = {}; tick(0.02)
    local before = refreshes.loc
    cvars.lossOfControlRoot = "0"; run(0.3); assert(refreshes.loc == before + 1)

    -- ---- loss of control: Edit Mode ----
    local system = edit.LossOfControl
    assert(system and system.name == "Loss of Control" and system.frame == frame and system.Available())
    assert(system.settings[1].label == "Size" and system.settings[1].min == 50 and system.settings[1].max == 200)
    system:OnEditMode(true)
    assert(frame.shown and frame.AbilityName.text == "Stunned" and frame.TimeLeft.NumberText.text == "67")
    tick(0.5); assert(frame.shown)
    system:OnEditMode(false); assert(not frame.shown)

    -- ---- loss of control: the red sweep on buttons ----
    locCooldowns[1] = {now, 5}
    actionCooldowns[1] = {now, 1.5, 1}                 -- the global cooldown: the sweep outlasts it
    actionCooldowns[2] = {now, 60, 1}                  -- no control on this button
    fire("LOSS_OF_CONTROL_UPDATE", "player")
    local sweep = ActionButton1.lossOfControlCooldown
    assert(sweep and sweep.shown and sweep.cd[2] == 5 and sweep.numbersHidden and near(sweep._SetSwipeColor[1], 0.17))
    assert(not ActionButton1Cooldown.shown, "the red sweep replaces the shorter cooldown")
    assert(ActionButton2Cooldown.shown and not ActionButton2.lossOfControlCooldown)
    actionCooldowns[1] = {now, 120, 1}                 -- a long cooldown stays under the sweep
    fire("LOSS_OF_CONTROL_UPDATE", "player")
    assert(sweep.shown and ActionButton1Cooldown.shown)
    local info = C_ActionBar.GetActionLossOfControlCooldownInfo(1)
    assert(info.isActive and not info.shouldReplaceNormalCooldown and info.duration == 5)
    locCooldowns[1] = nil
    fire("LOSS_OF_CONTROL_UPDATE", "player")
    assert(not sweep.shown and ActionButton1Cooldown.shown)
    info = C_ActionBar.GetActionLossOfControlCooldownInfo(1)
    assert(not info.isActive and info.duration == 0)

    -- ---- Forever's API ----
    loc = { {type = "SILENCE", spell = 15487, text = "SILENCE", icon = "i", start = now, duration = 5, priority = 3} }
    local data = C_LossOfControl.GetActiveLossOfControlData(1)
    assert(data.locType == "SILENCE" and data.displayText == "Silenced" and data.priority == 3 and data.displayType == 2)
    assert(C_LossOfControl.GetActiveLossOfControlDataCount() == 1 and C_LossOfControl.GetActiveLossOfControlData(2) == nil)
    assert(Constants.LossOfControlConsts.LOSS_OF_CONTROL_ACTIVE_INDEX == 1 and Enum.ScreenLocationType.LeftRight == 9)
    overlayed[5] = true; assert(C_SpellActivationOverlay.IsSpellOverlayed(5))

    -- ---- another art folder (the self-test harness's loose one) ----
    CenturionButtonVisuals.SetMedia("Elsewhere/")
    assert(LossOfControlFrame.blackBg.texture == "Elsewhere/LoCShadow.tga" and LossOfControlFrame.RedLineTop.texture == "Elsewhere/LoCRedLine.tga")
    assert(ActionButton3.SpellActivationAlert.ProcLoopFlipbook.texture == "Elsewhere/ProcLoop.tga", "glows already made follow")
"""


# Centurion's own alert rows, sent through the module: each must reach the client half and put its
# picture up, and no two that one class can have at once may share a place.
ROWS = r"""
    local rows, V = CenturionButtonVisuals.SpellAlertRows, CenturionButtonVisuals
    assert(#rows >= 11 and CenturionSpellAlertData == nil, "the shipped rows are there")
    V.SetMedia("Interface\\Centurion\\ButtonVisuals\\")
    CenturionSpellAlert_SetOverlays(rows)
    assert(#overlays == #rows)
    local halves = {[9] = {1, 2}, [11] = {7, 8}}
    local seen, textures = {}, {}
    for i, row in ipairs(rows) do
        assert(not seen[row[1]], "one row per aura: "..row[1])
        seen[row[1]], textures[row[2]] = row[3], true
        assert(overlays[i][2] == "Interface\\Centurion\\ButtonVisuals\\Overlays\\"..row[2])
        assert((row[8] ~= 0) == (row[9] + row[10] + row[11] ~= 0), "a glow needs a class set and a mask: "..row[1])
        fire("SPELL_ACTIVATION_OVERLAY_SHOW", row[1], overlays[i][2], row[3], row[4], row[5], row[6], row[7])
        for _, place in ipairs(halves[row[3]] or {row[3]}) do
            local up = false
            for _, o in ipairs(V.SpellAlerts.overlays) do
                up = up or (o.state and o.state ~= "out" and o.spellID == row[1] and o.location == place
                    and o.texture.texture == overlays[i][2])
            end
            assert(up, "picture up for "..row[1].." at "..place)
        end
        fire("SPELL_ACTIVATION_OVERLAY_HIDE", row[1]); run(0.2)
        for _, o in ipairs(V.SpellAlerts.overlays) do assert(not o.state, "gone: "..row[1]) end
    end
    local boon = 11
    for class, auras in pairs({mage = {12536, 22008}, druid = {16870, 69369}, shaman = {16246, 89745}, priest = {81314, 81315, 90383}, warlock = {17941}, warrior = {21887}}) do
        local taken = {[boon] = true}
        for _, aura in ipairs(auras) do
            assert(seen[aura] and not taken[seen[aura]], class.." "..aura.." has a place of its own")
            taken[seen[aura]] = true
        end
    end
    return textures
"""


def main(root):
    modules = Path(root) / MODULES
    lua = LuaRuntime()
    lua.execute(SETUP)
    for name in ("CenturionButtonVisualsArt.lua", "CenturionSpellAlertData.lua", "CenturionButtonVisuals.lua"):
        lua.execute(modules.joinpath(name).read_text(encoding="utf-8"))
    lua.execute(CHECK)
    drawn = {name + ".tga" for name in OVERLAYS}
    assert set(lua.execute(ROWS).keys()) == drawn, "every picture is drawn, and every drawing is used"

    # Without the client half the module stays out of the way.
    bare = LuaRuntime()
    bare.execute(modules.joinpath("CenturionButtonVisualsArt.lua").read_text(encoding="utf-8"))
    bare.execute(modules.joinpath("CenturionButtonVisuals.lua").read_text(encoding="utf-8"))
    assert bare.eval("CenturionButtonVisuals == nil and LossOfControlFrame == nil")
    print("button visuals: all checks passed")


if __name__ == "__main__":
    main(sys.argv[1])
