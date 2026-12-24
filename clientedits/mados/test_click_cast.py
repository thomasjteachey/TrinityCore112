"""Run with python test_click_cast.py <Mados source root> [wow workspace root].

Loads CenturionClickBindings.lua (the Click Cast Bindings window, its spellbook, macro window and
Key Bindings hooks, and the unit frame click rule) into Lua 5.1 (lupa) on the Edit Mode frame mock
and a stand-in for the client's C_ClickBindings API, then drives it the way a player would.
No running client or realm required.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

# What the client (Ui/ClickBindings.cpp) and the stock UI give the module.
CLIENT = r"""
    local region = getmetatable(UIParent).__index
    for _, name in ipairs({ "SetDesaturated", "SetBlendMode", "SetBackdropColor", "SetBackdropBorderColor",
            "EnableMouseWheel", "SetScrollChild", "SetVerticalScroll", "UpdateScrollChildRect", "SetHitRectInsets",
            "SetTextColor", "Raise", "SetCheckedTexture", "SetDisabledCheckedTexture", "SetMotionScriptsWhileDisabled" }) do
        region[name] = function() end
    end
    for _, state in ipairs({ "Normal", "Pushed", "Highlight" }) do
        region["Set" .. state .. "Texture"] = function(self) self[state] = self[state] or self:CreateTexture() end
        region["Get" .. state .. "Texture"] = function(self) return self[state] end
    end
    function region:IsMouseOver() return MOCK.over == self end
    function region:GetID() return self.id or 0 end
    function region:SetID(id) self.id = id end
    function region:HasScript(name) return self.kind == "Button" or self.kind == "CheckButton" end
    function region:Click(button) self.scripts.OnClick(self, button or "LeftButton") end
    function region:RegisterForClicks(...) self.clicks = { ... } end

    OKAY, YES, NO, UNKNOWN, SPELLBOOK = "Okay", "Yes", "No", "Unknown", "Spellbook"
    BOOKTYPE_SPELL, BOOKTYPE_PET, MAX_SPELLS, SPELLS_PER_PAGE = "spell", "pet", 1024, 12
    UIPanelWindows = { SpellBookFrame = { area = "left", pushable = 0 }, MacroFrame = { area = "left", pushable = 5 } }
    GameTooltip = { lines = {} }
    function GameTooltip:SetOwner() self.lines = {} end
    function GameTooltip:SetText(text) self.lines = { text } end
    function GameTooltip:AddLine(text) tinsert(self.lines, text) end
    function GameTooltip:Show() end
    function GameTooltip:Hide() self.lines = {} end
    function ClearCursor() MOCK.cursor = nil end
    function GetCursorInfo() if MOCK.cursor then return unpack(MOCK.cursor) end end
    function GetActiveTalentGroup() return MOCK.talentGroup or 1 end
    MOCK.cvars, MOCK.modifiedClicks = {}, {}
    function GetCVar(name)
        if MOCK.cvars[name] == nil then error("Couldn't find CVar named '" .. name .. "'") end
        return MOCK.cvars[name]
    end
    function SetCVar(name, value) MOCK.cvars[name] = tostring(value) end
    function GetModifiedClick(action) return MOCK.modifiedClicks[action] end
    function SetModifiedClick(action, key) MOCK.modifiedClicks[action] = key end
    function GetCurrentBindingSet() return 1 end
    function SaveBindings(which) MOCK.savedBindings = which end

    -- spells and macros
    MOCK.spells = {
        [2050] = { name = "Lesser Heal", icon = "heal" }, [17] = { name = "Power Word: Shield", icon = "shield" },
        [14751] = { name = "Inner Focus", icon = "focus", passive = true }, [2649] = { name = "Growl", icon = "growl" },
    }
    MOCK.book = { spell = { 2050, 17, 14751 }, pet = { 2649 } }
    MOCK.known = { [2050] = true, [17] = true }
    MOCK.macros = { [1] = { "Heal Me", "macroicon" }, [37] = { "Shield", "macroicon2" } }
    function GetSpellInfo(id) local s = MOCK.spells[id] if s then return s.name, "", s.icon end end
    function IsSpellKnown(id) return MOCK.known[id] or false end
    function GetMacroInfo(index) local m = MOCK.macros[index] if m then return m[1], m[2], "/cast x" end end
    function GetSpellTexture(slot, book) local id = MOCK.book[book][slot] return id and MOCK.spells[id].icon end
    function GetSpellLink(slot, book)
        local id = MOCK.book[book][slot]
        return id and ("|cff71d5ff|Hspell:" .. id .. "|h[" .. MOCK.spells[id].name .. "]|h|r")
    end
    function IsPassiveSpell(slot, book) local id = MOCK.book[book][slot] return id and MOCK.spells[id].passive or false end
    function SpellBook_GetSpellID(id) return id end

    CreateFrame("Frame", "GameMenuFrame", UIParent):Hide()
    CreateFrame("Frame", "SpellBookFrame", UIParent):Hide()
    SpellBookFrame.bookType = BOOKTYPE_SPELL
    for index = 1, 12 do
        local button = CreateFrame("CheckButton", "SpellButton" .. index, SpellBookFrame)
        button:SetID(index)
        button.w, button.h = 37, 37
        button:CreateTexture("SpellButton" .. index .. "IconTexture")
    end
    function SpellButton_OnClick(self, button) MOCK.cast = SpellBook_GetSpellID(self:GetID()) end
    function SpellButton_OnEnter(self) GameTooltip:SetOwner(self) GameTooltip:SetText("spell") end
    function SpellButton_UpdateButton(self) MOCK.bookUpdates = (MOCK.bookUpdates or 0) + 1 end

    CreateFrame("Frame", "MacroFrame", UIParent):Hide()
    MacroFrame.macroBase = 0
    for _, name in ipairs({ "MacroEditButton", "MacroDeleteButton", "MacroNewButton" }) do CreateFrame("Button", name, MacroFrame) end
    CreateFrame("Button", "MacroButton1", MacroFrame):SetID(1)
    function MacroButton_OnClick(self) MacroFrame.selectedMacro = MacroFrame.macroBase + self:GetID() end
    function MacroFrame_Update() for _, b in ipairs({ MacroEditButton, MacroDeleteButton, MacroNewButton }) do b:Enable() end end
    function MacroFrame_LoadUI() end

    CreateFrame("Button", "KeyBindingFrame", UIParent):Hide()
    for _, name in ipairs({ "Default", "Unbind", "Okay", "Cancel" }) do
        local button = CreateFrame("Button", "KeyBindingFrame" .. name .. "Button", KeyBindingFrame, "UIPanelButtonTemplate")
        button:SetScript("OnClick", function() MOCK.keyBindings = name KeyBindingFrame:Hide() end)
    end
    function CenturionQuickKeybind_AddButton()
        if not KeyBindingFrameQuickKeybindButton then
            CreateFrame("Button", "KeyBindingFrameQuickKeybindButton", KeyBindingFrame, "UIPanelButtonTemplate")
                :SetPoint("LEFT", KeyBindingFrameDefaultButton, "RIGHT", 0, 0)
        end
    end

    -- unit frames
    function EnumerateFrames(previous)
        local all = AllFrames()
        if not previous then return all[1] end
        for index, frame in ipairs(all) do
            if frame == previous then return all[index + 1] end
        end
    end
    local suffix = { LeftButton = "1", RightButton = "2", MiddleButton = "3", Button4 = "4", Button5 = "5" }
    function SecureButton_GetModifiedUnit(self, button) return self:GetAttribute("unit") end
    function SecureButton_GetModifiedAttribute(self, name, button)
        return self:GetAttribute("*" .. name .. suffix[button]) or self:GetAttribute(name .. suffix[button])
    end
    function SecureUnitButton_OnClick(self, button) MOCK.stock = { self, button, SecureButton_GetModifiedAttribute(self, "type", button) } end
    function SecureActionButton_OnClick(self, button) MOCK.action = { self, button, SecureButton_GetModifiedAttribute(self, "type", button) } end
    function UnitExists(unit) return unit ~= "party4" end
    function UnitFrame(name, unit)
        local frame = CreateFrame("Button", name, UIParent)
        frame:SetAttribute("*type1", "target")
        frame:SetAttribute("*type2", "menu")
        frame:SetAttribute("unit", unit)
        frame:SetScript("OnClick", SecureUnitButton_OnClick)
        return frame
    end
    UnitFrame("PartyMemberFrame1", "party1")
    UnitFrame("PartyMemberFrame4", "party4")

    -- C_ClickBindings, as Ui/ClickBindings.cpp behaves
    MOCK.modifiers = 0
    function MakeModifiers() return MOCK.modifiers end
    function GetStringFromModifiers(mods)
        local parts = {}
        if mods >= 4 then tinsert(parts, "ALT") mods = mods - 4 end
        if mods >= 2 then tinsert(parts, "CTRL") mods = mods - 2 end
        if mods >= 1 then tinsert(parts, "SHIFT") end
        return table.concat(parts, "-")
    end
    local DEFAULT = { { type = 3, actionID = 1, button = "LeftButton", modifiers = 0 }, { type = 3, actionID = 2, button = "RightButton", modifiers = 0 } }
    MOCK.profile, MOCK.tutorialShown = DEFAULT, false
    local function find(button, modifiers)
        local plain
        for _, b in ipairs(MOCK.profile) do
            if b.button == button and b.modifiers == modifiers then return b end
            if b.button == button and b.modifiers == 0 and b.type == 3 then plain = b end
        end
        return plain
    end
    C_ClickBindings = {
        CanSpellBeClickBound = function(id) local s = MOCK.spells[id] return s ~= nil and not s.passive end,
        GetProfileInfo = function() return MOCK.profile end,
        SetProfileByInfo = function(profile) MOCK.profile, MOCK.saves = profile, (MOCK.saves or 0) + 1 end,
        ResetCurrentProfile = function() MOCK.profile = DEFAULT end,
        GetTutorialShown = function() return MOCK.tutorialShown end,
        SetTutorialShown = function() MOCK.tutorialShown = true end,
        GetBindingType = function(button, modifiers) local b = find(button, modifiers) return b and b.type or 0 end,
        GetEffectiveInteractionButton = function(button, modifiers)
            local b = find(button, modifiers)
            return b and b.type == 3 and (b.actionID == 1 and "LeftButton" or "RightButton") or button
        end,
        ExecuteBinding = function(unit, button, modifiers) local b = find(button, modifiers) MOCK.executed = { unit, b.type, b.actionID } end,
    }
"""

TESTS = r"""
    local CB, frame = CenturionClickBindings, ClickBindingFrame
    local K = CB.KIND
    local function eq(got, want, what)
        if got ~= want then error((what or "value") .. ": got " .. tostring(got) .. ", want " .. tostring(want), 2) end
    end
    local function kinds()
        local out = {}
        for _, row in ipairs(CB.Rows()) do tinsert(out, row.kind) end
        return table.concat(out, " ")
    end
    local function row(index) return CB.Rows()[index] end
    local function click(index, button, modifiers)
        MOCK.modifiers = modifiers or 0
        CB.RowClicked(row(index), button)
        MOCK.modifiers = 0
    end

    -- names other code relies on
    eq(Enum.ClickBindingType.PetAction, 4, "enum")
    eq(Enum.ClickBindingInteraction.OpenContextMenu, 2, "enum")
    eq(InClickBindingMode(), false, "mode before opening")
    eq(SLASH_CLICKCASTING1, "/clickcasting") eq(SLASH_CLICKCASTING2, "/cc")
    eq(UIPanelWindows.ClickBindingFrame.pushable, 2, "panel priority")

    -- opening: defaults, an empty slot, the spellbook beside it, the About box the first time
    SlashCmdList.CLICKCASTING()
    eq(InClickBindingMode(), true, "mode")
    eq(kinds(), "1 2 2 3 5", "rows on a fresh profile")
    eq(select(2, CB.RowText(row(2))), "Left Button") eq(select(2, CB.RowText(row(3))), "Right Button")
    eq((CB.RowText(row(2))), "Target Unit Frame (Default)") eq((CB.RowText(row(3))), "Open Context Menu (Default)")
    eq((CB.RowText(row(5))), "|cff808080Empty|r", "empty slot is dimmed")
    eq(frame.AddBindingButton:IsEnabled(), false, "Add Binding while a slot is open")
    eq(frame:HasNewSlot(), true) eq(frame:HasEmptySlot(), true)
    eq(SpellBookFrame:IsShown(), true, "spellbook opens beside the window")
    eq(frame:GetFocusedFrame(), SpellBookFrame)
    eq(UIPanelWindows.SpellBookFrame.pushable, 3, "spellbook goes to the right")
    eq(UIPanelWindows.MacroFrame.pushable, 1, "macro window goes to the left")
    eq(frame.TutorialFrame:IsShown(), true, "About box on first open")
    frame.TutorialFrame:Hide()
    eq(MOCK.tutorialShown, true, "About box seen once closed")
    eq(frame.EnableMouseoverCastCheckbox:IsEnabled(), false, "no mouseover cast option in this client yet")
    eq(frame.MouseoverCastKeyDropdown:IsShown(), false)
    eq(frame:GetHeight(), 620)

    -- a spell from the book fills the slot; a passive one does not; nothing is cast
    SpellButton_OnClick(SpellButton3, "LeftButton")
    eq(frame:HasEmptySlot(), true, "passive spell refused")
    SpellButton_OnEnter(SpellButton3)
    eq(GameTooltip.lines[2], CLICK_BINDING_NOT_AVAILABLE, "tooltip of a spell that cannot be bound")
    -- an empty square, numbered like the next tab's first spell: no glow, no binding
    SpellButton_UpdateButton(SpellButton1)
    eq(SpellButton1.ClickBindingHighlight:IsShown(), true, "a bindable spell glows")
    SpellButton1IconTexture:Hide()
    SpellButton_UpdateButton(SpellButton1)
    eq(SpellButton1.ClickBindingHighlight:IsShown(), false, "an empty square does not glow")
    SpellButton_OnClick(SpellButton1, "LeftButton")
    eq(frame:HasEmptySlot(), true, "nor does it fill the slot")
    SpellButton1IconTexture:Show()
    SpellButton_OnClick(SpellButton1, "LeftButton")
    eq(MOCK.cast, nil, "no cast in click binding mode")
    eq(frame:HasNewSlot(), true) eq(frame:HasEmptySlot(), false)
    eq((CB.RowText(row(5))), "Lesser Heal")
    eq(frame.pendingChanges, true)
    -- another click replaces what the open slot holds
    SpellButton_OnClick(SpellButton2, "LeftButton")
    eq(kinds(), "1 2 2 3 5") eq((CB.RowText(row(5))), "Power Word: Shield")
    SpellButton_OnClick(SpellButton1, "LeftButton")

    -- binding it to the left button takes that button from Target
    click(5, "LeftButton")
    eq(kinds(), "1 2 2 3 4", "the slot became a binding")
    eq(row(5).info.button, "LeftButton") eq(row(5).unbound, false)
    eq(row(2).unbound, true, "Target lost the left button")
    eq(select(2, CB.RowText(row(2))), "|cffff2020" .. CLICK_BINDINGS_UNBOUND_TEXT .. "|r")
    eq(frame.UnboundText:GetText(), "Target Unit Frame (Default) Unbound")
    eq(frame.AddBindingButton:IsEnabled(), true)
    eq(frame:HasNewSlot(), false)
    -- with no open slot a click in the book does nothing
    SpellButton_OnClick(SpellButton2, "LeftButton")
    eq(#CB.Rows(), 5)

    -- Add Binding, a macro, Shift + right button
    frame.AddBindingButton:Click()
    eq(kinds(), "1 2 2 3 4 5") eq(frame.UnboundText:GetText(), "")
    frame.MacrosPortrait:Click()
    eq(MacroFrame:IsShown(), true) eq(SpellBookFrame:IsShown(), false) eq(frame:GetFocusedFrame(), MacroFrame)
    MacroFrame_Update()
    eq(MacroNewButton:IsEnabled(), false, "macros cannot be added while bindings point at them")
    eq(MacroEditButton:IsEnabled(), false) eq(MacroDeleteButton:IsEnabled(), false)
    MacroNewButton:GetScript("OnEnter")(MacroNewButton)
    eq(GameTooltip.lines[1], CLICK_BINDING_BUTTON_DISABLED)
    MacroButton_OnClick(MacroButton1, "LeftButton")
    eq(MacroFrame.selectedMacro, 1, "the macro is still selected")
    eq((CB.RowText(row(6))), "Heal Me (Macro)")
    click(6, "RightButton", 1)
    eq(select(2, CB.RowText(row(6))), "SHIFT-Right Button")
    eq(row(3).unbound, false, "plain right button keeps the menu")

    -- order: bound rows by button name then modifiers, unbound rows after, the open slot last
    frame.AddBindingButton:Click()
    frame:AddNewAction(Enum.ClickBindingType.Spell, 17)
    click(7, "Button4")
    eq(row(5).info.button, "Button4") eq(row(6).info.button, "LeftButton") eq(row(7).info.button, "RightButton")
    MOCK.cursor = { "spell", 1, "pet" }
    FireEvent("ACTIONBAR_SHOWGRID")
    eq(CB.Lines()[5].IconHighlight:IsShown(), true, "rows light up while something bindable is held")
    eq(CB.Lines()[2].IconHighlight:IsShown(), false, "built-in rows do not")
    frame.ScrollBox:Click()
    eq(MOCK.cursor, nil, "the drop takes the cursor")
    FireEvent("ACTIONBAR_HIDEGRID")
    eq(CB.Lines()[5].IconHighlight:IsShown(), false)
    eq(kinds(), "1 2 2 3 4 4 4 4") eq(row(8).unbound, true) eq(row(8).info.type, Enum.ClickBindingType.PetAction)
    eq((CB.RowText(row(8))), "|cff808080Growl|r")
    -- the same action dropped again does not make a second unbound row
    MOCK.cursor = { "spell", 1, "pet" }
    frame.ScrollBox:Click()
    eq(#CB.Rows(), 8, "one unbound row per action")
    -- dropping on a row changes what that row casts and keeps its button
    MOCK.cursor = { "macro", 37 }
    click(6, "MiddleButton")
    eq(row(6).info.type, Enum.ClickBindingType.Macro) eq(row(6).info.actionID, 37) eq(row(6).info.button, "LeftButton")
    -- an item on the cursor is not an action: the click binds instead
    MOCK.cursor = { "item", 6948 }
    click(8, "MiddleButton", 4)
    eq(MOCK.cursor, nil) eq(row(7).info.button, "MiddleButton") eq(row(7).info.modifiers, 4)
    eq(select(2, CB.RowText(row(7))), "ALT-Middle Button")

    -- deleting; the built-in rows have no delete button
    MOCK.over = CB.Lines()[5]
    CB.Lines()[5]:GetScript("OnEnter")(CB.Lines()[5])
    eq(CB.Lines()[5].DeleteButton:IsShown(), true)
    CB.Lines()[2]:GetScript("OnEnter")(CB.Lines()[2])
    eq(CB.Lines()[2].DeleteButton:IsShown(), false)
    MOCK.over = nil
    CB.Lines()[5].DeleteButton:Click()
    eq(#CB.Rows(), 7) eq(row(5).info.button, "LeftButton")

    -- closing with changes asks first; Save writes only what is bound
    frame.CloseButton:Click()
    eq(frame:IsShown(), true) eq(MOCK.popups.CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS ~= nil, true)
    PressPopup("CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS", 2)
    frame.SaveButton:Click()
    eq(frame:IsShown(), false) eq(MOCK.saves, 1)
    eq(MacroFrame:IsShown(), false, "the window beside it closes too")
    eq(UIPanelWindows.SpellBookFrame.pushable, 0, "panel priorities restored") eq(UIPanelWindows.MacroFrame.pushable, 5)
    MacroFrame_Update()
    eq(MacroNewButton:IsEnabled(), true) eq(MacroNewButton:GetScript("OnEnter"), nil)
    local saved = {}
    for _, b in ipairs(MOCK.profile) do tinsert(saved, b.type .. ":" .. b.actionID .. ":" .. b.button .. ":" .. b.modifiers) end
    eq(table.concat(saved, " "), "3:2:RightButton:0 2:37:LeftButton:0 4:2649:MiddleButton:4 2:1:RightButton:1", "saved profile")
    SpellButton_OnClick(SpellButton1, "LeftButton")
    eq(MOCK.cast, 1, "the spellbook casts again outside the mode")

    -- unit frames ----------------------------------------------------------
    local party = PartyMemberFrame1
    eq(party:GetScript("OnClick"), SecureUnitButton_OnClick, "existing unit frames run the new click rule")
    eq(party.clicks[1], "AnyUp", "every mouse button reaches a unit frame")
    local late = UnitFrame("RaidPullout1Button1ClearButton", "raid3")
    eq(late:GetScript("OnClick"), CB.UnitFrameClick, "frames made later get it from the template")
    -- a raid pull-out: Blizzard_RaidUI makes the button, then limits it to two mouse buttons
    function RaidPulloutButton_OnLoad(self) self:RegisterForClicks("LeftButtonUp", "RightButtonUp") end
    FireEvent("ADDON_LOADED", "Blizzard_RaidUI")
    local pullout = UnitFrame("RaidPullout2Button1ClearButton", "raid4")
    RaidPulloutButton_OnLoad(pullout)
    eq(pullout.clicks[1], "AnyUp", "every mouse button reaches a new raid pull-out")
    local function press(target, button, modifiers)
        MOCK.modifiers, MOCK.stock, MOCK.executed, MOCK.action = modifiers or 0, nil, nil, nil
        target:GetScript("OnClick")(target, button)
        MOCK.modifiers = 0
    end
    press(party, "LeftButton")
    eq(MOCK.executed[1], "party1") eq(MOCK.executed[2], Enum.ClickBindingType.Macro) eq(MOCK.executed[3], 37)
    eq(MOCK.stock, nil, "a bound cast replaces targeting")
    press(party, "RightButton")
    eq(MOCK.stock[2], "RightButton") eq(MOCK.stock[3], "menu")
    press(party, "RightButton", 1)
    eq(MOCK.executed[3], 1, "Shift + right button casts its own binding")
    press(party, "MiddleButton", 4)
    eq(MOCK.executed[2], Enum.ClickBindingType.PetAction)
    press(party, "MiddleButton")
    eq(MOCK.executed, nil) eq(MOCK.stock[3], nil, "an unbound button with no frame action falls through")
    press(PartyMemberFrame4, "LeftButton")
    eq(MOCK.executed, nil, "no cast at a unit that is not there")
    -- Target is unbound now: a plain left click on a frame with no cast bound must not target
    MOCK.profile = { { type = 3, actionID = 2, button = "RightButton", modifiers = 0 }, { type = 3, actionID = 1, button = "Button4", modifiers = 0 } }
    press(party, "LeftButton")
    eq(MOCK.stock, nil, "target runs only for the button bound to it")
    press(party, "Button4")
    eq(MOCK.stock[2], "LeftButton", "the button bound to Target acts as the frame's left button") eq(MOCK.stock[3], "target")
    press(party, "RightButton", 2)
    eq(MOCK.stock[3], "menu", "a modifier with no binding of its own keeps the built-in action")

    -- a frame that knows its member by name (squad frames)
    local squad = CreateFrame("Button", "CenturionSquadFrame1Member1", UIParent)
    squad:SetAttribute("type1", "macro") squad:SetAttribute("type2", "macro")
    MOCK.profile = { { type = 1, actionID = 2050, button = "LeftButton", modifiers = 0 }, { type = 3, actionID = 1, button = "Button4", modifiers = 0 } }
    MOCK.action, MOCK.executed = nil, nil
    CenturionClickBindings_NamedClick(squad, "LeftButton", "Thrall")
    eq(MOCK.executed[1], "Thrall") eq(MOCK.executed[3], 2050) eq(MOCK.action, nil)
    CenturionClickBindings_NamedClick(squad, "Button4", "Thrall")
    eq(MOCK.action[2], "LeftButton", "Target on a squad frame is its left click action")
    CenturionClickBindings_NamedClick(squad, "RightButton", "Thrall")
    eq(MOCK.action[2], "RightButton", "an unbound button keeps the squad frame's own action")

    -- reopening shows the saved profile; reset keeps the player's actions, unbound ----------
    MOCK.profile = { { type = 3, actionID = 2, button = "RightButton", modifiers = 0 }, { type = 1, actionID = 2050, button = "LeftButton", modifiers = 0 },
        { type = 1, actionID = 17, button = "LeftButton", modifiers = 1 } }
    ToggleClickBindingFrame()
    eq(frame.TutorialFrame:IsShown(), false, "About box only the first time")
    eq(kinds(), "1 2 2 3 4 4 5")
    eq(row(2).unbound, true) eq(row(2).info.actionID, 1, "a built-in action missing from the profile is listed unbound")
    eq(frame.pendingChanges, false)
    frame.ResetButton:Click()
    PressPopup("CONFIRM_RESET_CLICK_BINDINGS", 1)
    eq(kinds(), "1 2 2 3 4 4 5")
    eq(row(2).info.button, "LeftButton") eq(row(5).unbound, true) eq(row(6).unbound, true)
    eq(#MOCK.profile, 2, "the stored profile is the default one")
    eq(frame.pendingChanges, false)

    -- a spell the player loses leaves the list; another talent group has its own profile
    MOCK.known[17] = nil
    FireEvent("SPELLS_CHANGED")
    eq(kinds(), "1 2 2 3 4 5")
    MOCK.talentGroup, MOCK.profile = 2, { { type = 3, actionID = 1, button = "LeftButton", modifiers = 0 } }
    FireEvent("ACTIVE_TALENT_GROUP_CHANGED", 2, 1)
    eq(kinds(), "1 2 2 3 5") eq(row(3).unbound, true)

    -- the open slot can be removed, and closing without changes does not ask
    CB.RowDeleted(row(5))
    eq(frame.AddBindingButton:IsEnabled(), true) eq(frame.pendingChanges, false)
    frame.CloseButton:Click()
    eq(frame:IsShown(), false)

    -- Mouseover Cast, once the client has the option
    MOCK.cvars.enableMouseoverCast = "0"
    ToggleClickBindingFrame()
    local check = frame.EnableMouseoverCastCheckbox
    eq(check:IsEnabled(), true) eq(check:GetChecked(), nil)
    check:Click()
    eq(MOCK.cvars.enableMouseoverCast, "1") eq(check:GetChecked(), 1)
    eq(frame.MouseoverCastKeyDropdown:IsShown(), true) eq(frame:GetHeight(), 645, "room for the key menu")
    eq(#frame.MouseoverCastKeyDropdown.menu, 4) eq(frame.MouseoverCastKeyDropdown.menu[1].checked, true)
    frame.MouseoverCastKeyDropdown.menu[3].func()
    eq(MOCK.modifiedClicks.MOUSEOVERCAST, "CTRL") eq(MOCK.savedBindings, 1)
    MOCK.cvars.enableMouseoverCast = "0"
    FireEvent("CVAR_UPDATE", "ENABLE_MOUSEOVER_CAST", "0")
    eq(frame.MouseoverCastKeyDropdown:IsShown(), false) eq(frame:GetHeight(), 620)
    ToggleClickBindingFrame()

    -- the Key Bindings window's button: after Reset To Default, before Quick Keybind Mode
    local button = KeyBindingFrameClickCastingButton
    eq(button:GetText(), "Click Casting")
    eq(select(2, button:GetPoint(1)), KeyBindingFrameDefaultButton)
    eq(select(2, KeyBindingFrameQuickKeybindButton:GetPoint(1)), button)
    KeyBindingFrame:Show() GameMenuFrame:Show()
    button:Click()
    eq(MOCK.keyBindings, "Cancel") eq(GameMenuFrame:IsShown(), false) eq(frame:IsShown(), true)
    ToggleClickBindingFrame()
    KeyBindingFrame:Show()
    KeyBindingFrame.bindingsChanged = 1
    button:Click()
    eq(frame:IsShown(), false, "unsaved key bindings are asked about first")
    PressPopup("CONFIRM_SAVE_BINDINGS_FOR_CLICK_CAST", 1)
    eq(MOCK.keyBindings, "Okay") eq(frame:IsShown(), true)
"""


def exercise(root, wow):
    modules = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"
    lua = LuaRuntime()

    def load(path):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))

    lua.execute("table.unpack = unpack; math.type = function() return 'number' end")
    load(wow / "clientedits/framexml/editmode_test/mock_wow.lua")
    lua.execute(CLIENT)
    load(modules / "CenturionClickBindingsArt.lua")
    load(modules / "CenturionClickBindings.lua")
    lua.execute(TESTS)
    print("click cast bindings: ok")


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
