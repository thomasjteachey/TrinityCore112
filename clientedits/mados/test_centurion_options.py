"""Run with python test_centurion_options.py <Mados source root> [wow workspace root].

The Centurion options pages (Interface > Game > Centurion) without a client: loads Options.lua,
GamePadOptions.lua and CENTURION_Options.lua into Lua 5.1 (lupa) on a frame mock, beside the
stock InterfaceOptionsFrame.lua read from the client's own archives, and checks

  * the pages sit in the list in the designed order and open when Centurion is selected,
  * every section fits the 413 x 428 panel and no two sections of a column overlap,
  * every control shows its setting and writes it back,
  * the pages and boxes the redesign removed are gone,
  * the other modules that add options still compile.
"""

from contextlib import ExitStack
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
format, gmatch, tinsert, floor, ceil, min, max = string.format, string.gmatch, table.insert, math.floor, math.ceil, math.min, math.max
strlower = string.lower
function wipe(t) for k in pairs(t) do t[k] = nil end end
local function noop() end
function issecure() return true end
function securecall(fn, ...) return fn(...) end
PlaySound, CloseDropDownMenus, PanelTemplates_SetTab, PanelTemplates_TabResize = noop, noop, noop, noop
PanelTemplates_SetNumTabs, PanelTemplates_UpdateTabs, ToggleDropDownMenu, HideUIPanel = noop, noop, noop, noop
GameTooltip_Hide = noop
function HideUIPanel(frame) frame:Hide() end
function GetTime() return 0 end
function GetNumBindings() return 0 end
function GetBindingText(command) return command end

CVARS = {
    centurionNameTags = "1", centurionOutline = "1", centurionSolidZoom = "0", centurionHDPortraits = "1",
    centurionHDFonts = "1", centurionIconSnap = "0", clothPhysics = "0.5", bodyJiggle = "0.5", battleWear = "0.5", bloodSpray = "1", crunch = "0.4", killCam = "0", showSwingTimer = "0", rightClickAutoShot = "1",
    autoRangedCombat = "1", gamepadEnabled = "1", gamepadFaceMovement = "1", gamepadFollowCamera = "0",
    gamepadInvertY = "0", gamepadHUD = "1", gamepadCameraSpeed = "1.00", gamepadCursorSpeed = "1.20",
    gamepadLeftDeadzone = "0.20", gamepadRightDeadzone = "0.20", gamepadDualSense = "0", gamepadState = "-1",
    gamepadBindings = "A=JUMP;", ragdollDeaths = "1", matchMusic = "1",
}
function GetCVar(name)
    if CVARS[name] == nil then error("unknown cvar " .. name) end
    return CVARS[name]
end
function SetCVar(name, value) CVARS[name] = tostring(value) end

-- frames
local methods = {}
local meta = { __index = function(self, key)
    if methods[key] then return methods[key] end
    if type(key) == "string" and string.find(key, "^[A-Z]") then return noop end
end }
FRAMES = {}
function CreateFrame(kind, name, parent, template)
    -- frameParent, not parent: the stock list reads a panel's own "parent" field as its category
    local f = setmetatable({ kind = kind, name = name, frameParent = parent, template = template, scripts = {},
        shown = true, enabled = true, points = {}, width = 0, height = 0 }, meta)
    table.insert(FRAMES, f)
    if name then
        _G[name] = f
        if template == "InterfaceOptionsCheckButtonTemplate" then _G[name .. "Text"] = CreateFrame("FontString") end
        if template == "OptionsSliderTemplate" then
            for _, part in ipairs({ "Text", "High", "Low" }) do _G[name .. part] = CreateFrame("FontString") end
        end
    end
    return f
end
function methods:GetName() return self.name end
function methods:GetParent() return self.frameParent end
function methods:SetParent(parent) self.frameParent = parent end
function methods:SetScript(key, fn) self.scripts[key] = fn end
function methods:GetScript(key) return self.scripts[key] end
function methods:HookScript(key, fn)
    local old = self.scripts[key]
    self.scripts[key] = old and function(...) old(...) fn(...) end or fn
end
function methods:Show()
    local was = self.shown
    self.shown = true
    if not was and self.scripts.OnShow then self.scripts.OnShow(self) end
end
function methods:Hide() self.shown = false end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown end
function methods:SetText(text) self.text = text end
function methods:GetText() return self.text end
function methods:GetStringWidth() return #(self.text or "") * 6 end
function methods:SetWidth(w) self.width = w end
function methods:SetHeight(h) self.height = h end
function methods:SetSize(w, h) self.width, self.height = w, h end
function methods:GetWidth() return self.width end
function methods:GetHeight() return self.height end
function methods:ClearAllPoints() self.points = {} end
function methods:SetPoint(point, a, b, c, d)
    local relative, relativePoint, x, y
    if type(a) == "number" or a == nil then relative, relativePoint, x, y = self.frameParent, point, a, b
    else relative, relativePoint, x, y = a, b, c, d end
    if type(relative) == "string" then relative = _G[relative] end
    table.insert(self.points, { point = point, relative = relative, relativePoint = relativePoint, x = x or 0, y = y or 0 })
end
function methods:GetPoint(i) local p = self.points[i or 1] if p then return p.point, p.relative, p.relativePoint, p.x, p.y end end
function methods:SetChecked(on) self.checked = on and true or false end
function methods:GetChecked() return self.checked and 1 or nil end
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:IsEnabled() return self.enabled and 1 or nil end
function methods:SetMinMaxValues(lo, hi) self.lo, self.hi = lo, hi end
function methods:GetMinMaxValues() return self.lo, self.hi end
function methods:SetValueStep(step) self.step = step end
function methods:SetValue(value)
    self.value = value
    if self.scripts.OnValueChanged then self.scripts.OnValueChanged(self, value) end
end
function methods:GetValue() return self.value end
function methods:SetID(id) self.id = id end
function methods:GetID() return self.id end
function methods:GetFontString() self.fontString = self.fontString or CreateFrame("FontString") return self.fontString end
function methods:CreateFontString(name) local f = CreateFrame("FontString", name, self) f.isString = true return f end
function methods:CreateTexture() return CreateFrame("Texture", nil, self) end
function methods:RegisterEvent(event) self.events = self.events or {} self.events[event] = true end
function methods:UnregisterEvent(event) if self.events then self.events[event] = nil end end
function methods:Click() if self.scripts.OnClick then self.scripts.OnClick(self, "LeftButton") end end
function FireEvent(event, ...)
    for _, f in ipairs(FRAMES) do
        if f.events and f.events[event] and f.scripts.OnEvent then f.scripts.OnEvent(f, event, ...) end
    end
end
function RunUpdates()
    for _, f in ipairs(FRAMES) do
        if f.shown and f.scripts.OnUpdate and f.kind == "Frame" and not f.name then f.scripts.OnUpdate(f, 0.5) end
    end
end
-- what a box's OnClick sees after the player's click
function ClickCheck(check)
    check.checked = not check.checked
    check.scripts.OnClick(check, "LeftButton")
end

UIParent = CreateFrame("Frame", "UIParent")
GameTooltip = CreateFrame("GameTooltip", "GameTooltip")
DEFAULT_CHAT_FRAME = CreateFrame("Frame")

-- drop-down menus: Initialize keeps the builder, Open runs it and returns the rows
function UIDropDownMenu_SetWidth(frame, width) frame.dropWidth = width end
function UIDropDownMenu_Initialize(frame, fn) frame.initialize = fn end
function UIDropDownMenu_SetSelectedValue(frame, value) frame.selectedValue = value end
function UIDropDownMenu_SetText(frame, text) frame.dropText = text end
function UIDropDownMenu_CreateInfo() return {} end
local opened
function UIDropDownMenu_AddButton(info) table.insert(opened, info) end
function OpenDropDown(frame)
    opened = {}
    frame.initialize(frame, 1)
    return opened
end
function ChooseDropDown(frame, value)
    for _, info in ipairs(OpenDropDown(frame)) do
        if info.value == value then info.func(info) return true end
    end
end

-- the stock Interface Options window, as far as InterfaceOptionsFrame.lua needs it
InterfaceOptionsFrame = CreateFrame("Frame", "InterfaceOptionsFrame")
InterfaceOptionsFrame.shown = false
InterfaceOptionsFramePanelContainer = CreateFrame("Frame", "InterfaceOptionsFramePanelContainer")
InterfaceOptionsFramePanelContainer.width, InterfaceOptionsFramePanelContainer.height = 413, 428
InterfaceOptionsFrameCategories = CreateFrame("Frame", "InterfaceOptionsFrameCategories")
InterfaceOptionsFrameCategories.buttons = {}
for i = 1, 21 do
    local button = CreateFrame("Button", "InterfaceOptionsFrameCategoriesButton" .. i, InterfaceOptionsFrameCategories)
    button.shown = false
    button.toggle = CreateFrame("Button", nil, button)
    InterfaceOptionsFrameCategories.buttons[i] = button
end
InterfaceOptionsFrameAddOns = CreateFrame("Frame", "InterfaceOptionsFrameAddOns")
InterfaceOptionsFrameAddOns.buttons = { CreateFrame("Button", nil, InterfaceOptionsFrameAddOns) }
InterfaceOptionsFrameCategoriesList = CreateFrame("ScrollFrame", "InterfaceOptionsFrameCategoriesList")
InterfaceOptionsFrameCategoriesList.shown = false
InterfaceOptionsFrameCategoriesList.offset = 0
InterfaceOptionsFrameCategoriesListScrollBar = CreateFrame("Slider", "InterfaceOptionsFrameCategoriesListScrollBar")
InterfaceOptionsFrameCategoriesListScrollBar.scripts.OnValueChanged = function(self, value)
    InterfaceOptionsFrameCategoriesList.offset = math.floor(value / 18 + 0.5)
    InterfaceCategoryList_Update()
end
InterfaceOptionsFrameAddOnsList = CreateFrame("ScrollFrame", "InterfaceOptionsFrameAddOnsList")
InterfaceOptionsFrameTab1 = CreateFrame("Button", "InterfaceOptionsFrameTab1")
InterfaceOptionsFrameOkay = CreateFrame("Button", "InterfaceOptionsFrameOkay")
function FauxScrollFrame_GetOffset(frame) return frame.offset or 0 end
function FauxScrollFrame_Update(frame, items, shown, height)
    local bar = _G[frame.name .. "ScrollBar"]
    if bar then
        bar.lo, bar.hi = 0, math.max(0, items - shown) * 18
        if (frame.offset or 0) > math.max(0, items - shown) then frame.offset = math.max(0, items - shown) end
    end
end
function OptionsList_DisplayScrollBar(frame) _G[frame:GetName() .. "List"].shown = true end
function OptionsList_HideScrollBar(frame) _G[frame:GetName() .. "List"].shown = false end
function OptionsList_ClearSelection(list) list.selection = nil end
function OptionsList_SelectButton(list, button) list.selection = button.element end
function OptionsList_HideButton(button) button.shown = false button.element = nil end
function OptionsList_DisplayButton(button, element) button.shown = true button.element = element end
function OptionsListButtonToggle_OnClick(toggle) InterfaceOptionsListButton_ToggleSubCategories(toggle:GetParent()) end
function OptionsFrame_OnHide() end
CONTROLS_LABEL = "Controls"
"""

STOCK_PAGES = r"""
-- the stock Game list of 3.3.5, before any Centurion script runs
for _, name in ipairs({ "Controls", "Combat", "Display", "Objectives", "Social", "ActionBars", "Names", "Combat Text",
    "Status Text", "UnitFrames", "Buffs and Debuffs", "Camera", "Mouse", "Features", "Help" }) do
    local panel = CreateFrame("Frame", nil, UIParent)
    panel.name = name
    panel.shown = false
    InterfaceOptions_AddCategory(panel)
end
function ListRows()
    local rows = {}
    for _, button in ipairs(InterfaceOptionsFrameCategories.buttons) do
        if button.shown and button.element then
            rows[#rows + 1] = (button.element.parent and "  " or "") .. button.element.name
        end
    end
    return rows
end
function SelectRow(name)
    for _, button in ipairs(InterfaceOptionsFrameCategories.buttons) do
        if button.shown and button.element and button.element.name == name and not button.element.parent then
            InterfaceOptionsListButton_OnClick(button, "LeftButton")
            return true
        end
    end
end
"""

MODULES = r"""
-- what the modules behind CENTURION_Options.lua and the home page give it
AUCTION = { auto = true, panel = true, gearOnly = false, normalize = false, verbose = false, duration = 2,
    minBuyout = 100, minDeposit = 1, undercutFloor = 0, undercutBid = 100, maxPages = 3 }
CenturionAutoAuction_Options = {
    Get = function(key) return AUCTION[key] end,
    Set = function(key, value) AUCTION[key] = value end,
    ParseMoney = function(text) return tonumber(text) end,
    FormatMoney = function(copper) return tostring(copper) end,
}
DIMINISH_REFRESHES = 0
function CenturionDiminish_Refresh() DIMINISH_REFRESHES = DIMINISH_REFRESHES + 1 end
MACRO_GLOBALS = false
function ClassBoot_IncludeGlobals() return MACRO_GLOBALS end
function ClassBoot_SetIncludeGlobals(on) MACRO_GLOBALS = on end
function CenturionDefaults_ApplyNow() DEFAULTS_APPLIED = "now" end
function CenturionDefaults_ApplyNextLogin() DEFAULTS_APPLIED = "next" end
PACKS = { active = 5, supported = 511, status = "3 packs" }
function CenturionGetGraphicsPacks() return PACKS.active, PACKS.status, PACKS.active, PACKS.supported end
function CenturionSetGraphicsPack(index, on)
    local bit = 2 ^ (index - 1)
    local has = math.floor(PACKS.active / bit) % 2 == 1
    if on and not has then PACKS.active = PACKS.active + bit elseif not on and has then PACKS.active = PACKS.active - bit end
    return true
end
SWING_REFRESHES = 0
function CenturionSwingTimer_Refresh() SWING_REFRESHES = SWING_REFRESHES + 1 end
function CenturionEditMode_Open() EDIT_MODE_OPENED = true end
"""

CHECKS = r"""
local failures, count = {}, 0
local function check(what, got, want)
    count = count + 1
    if got ~= want then
        failures[#failures + 1] = ("%s: got %s, want %s"):format(what, tostring(got), tostring(want))
    end
end

-- 1. the list ---------------------------------------------------------------------------
check("pages stay folded until Centurion is selected", table.concat(ListRows(), "|"):find("  ", 1, true), nil)
check("Centurion row", SelectRow("Centurion"), true)
RunUpdates()
local rows = ListRows()
local tail = {}
for i = #rows - 8, #rows do tail[#tail + 1] = rows[i] end
check("list under Centurion", table.concat(tail, "|"),
    "Centurion|  Combat|  Battlegrounds|  Unit Frames|  Graphics|  Gamepad|  Gamepad Bindings|  Auction House|  Presets")
check("home page shown", InterfaceOptionsFramePanelContainer.displayedPanel, CenturionOptionsPanel)
check("list scrolled to its end", InterfaceOptionsFrameCategoriesList.offset, 24 - 21)

-- a page a later module adds to the list by itself lands under the designed ones
local extra = CreateFrame("Frame", "ExtraPage", UIParent)
extra.name, extra.parent = "Damage Meter", "Centurion"
InterfaceOptions_AddCategory(extra)
check("self-added page is not folded away", extra.hidden, false)

-- 2. removed ----------------------------------------------------------------------------
for _, name in ipairs({ "CenturionControlOptionsPanel", "CenturionPvPOptionsPanel", "CenturionAutoRangedCombatCheck",
    "CenturionOptionsQuickKeybind" }) do
    check(name .. " is gone", _G[name], nil)
end

-- 3. every page fits the panel ----------------------------------------------------------
local PANEL_HEIGHT, MARGIN = 428, 16
for _, name in ipairs({ "CenturionOptionsPanel", "CenturionCombatOptionsPanel", "CenturionUnitFrameOptionsPanel",
    "CenturionGraphicsPacksPanel" }) do
    local panel = _G[name]
    local bottoms = {}
    for _, slot in ipairs(panel.slots) do
        local section = panel.sections[slot.key]
        if section and section.used > 0 then
            local column = slot.column or 1
            local _, relative, _, x, y = section:GetPoint(1)
            check(name .. "." .. slot.key .. " hangs off its page", relative, panel)
            if bottoms[column] then
                check(name .. "." .. slot.key .. " starts under the section above", y <= bottoms[column] - 10, true)
            end
            bottoms[column] = y - section.used
            check(name .. "." .. slot.key .. " ends inside the panel", bottoms[column] >= -(PANEL_HEIGHT - MARGIN), true)
            check(name .. "." .. slot.key .. " starts inside the panel", x >= MARGIN and x + section:GetWidth() <= 413 - MARGIN, true)
        end
    end
end
check("graphics status line under both columns", select(5, CenturionGraphicsPacksStatus:GetPoint(1)) < -200, true)
check("graphics status line inside the panel", select(5, CenturionGraphicsPacksStatus:GetPoint(1)) - 32 >= -(PANEL_HEIGHT - 30), true)

-- 4. every control reads and writes its setting -----------------------------------------
local function Open(name)
    CenturionOptions.Open(name)
    check(name .. " opens", InterfaceOptionsFramePanelContainer.displayedPanel, _G[name])
end

local function CVarBox(page, box, cvar)
    Open(page)
    local check_ = _G[box]
    check(box .. " exists", type(check_), "table")
    for _, value in ipairs({ "1", "0" }) do
        CVARS[cvar] = value
        _G[page]:Hide() _G[page]:Show()
        check(box .. " shows " .. cvar .. " " .. value, check_:GetChecked() and "1" or "0", value)
    end
    ClickCheck(check_)
    check(box .. " writes " .. cvar, CVARS[cvar], "1")
    ClickCheck(check_)
    check(box .. " clears " .. cvar, CVARS[cvar], "0")
end
CVarBox("CenturionOptionsPanel", "CenturionNameTagsCheck", "centurionNameTags")
CVarBox("CenturionOptionsPanel", "CenturionOutlineCheck", "centurionOutline")
if MATCH_MUSIC then CVarBox("CenturionMatchOptionsPanel", "CenturionMatchMusicCheck", "matchMusic") end
CVarBox("CenturionOptionsPanel", "CenturionSolidZoomCheck", "centurionSolidZoom")
CVarBox("CenturionCombatOptionsPanel", "CenturionSwingTimerCheck", "showSwingTimer")
check("swing timer bars told of the change", SWING_REFRESHES, 2)
CVarBox("CenturionCombatOptionsPanel", "CenturionRightClickAutoShotCheck", "rightClickAutoShot")
CVarBox("CenturionGraphicsPacksPanel", "CenturionHDFontsCheck", "centurionHDFonts")
CVarBox("CenturionGraphicsPacksPanel", "CenturionIconSnapCheck", "centurionIconSnap")
CVarBox("CenturionGraphicsPacksPanel", "CenturionHDPortraitsCheck", "centurionHDPortraits")
for box, cvar in pairs({ CenturionGamePadEnable = "gamepadEnabled", CenturionGamePadFace = "gamepadFaceMovement",
    CenturionGamePadInvert = "gamepadInvertY", CenturionGamePadHUDCheck = "gamepadHUD" }) do
    CVARS.gamepadEnabled = "1"
    CVarBox("CenturionGamePadPanel", box, cvar)
end
CVARS.gamepadEnabled, CVARS.gamepadFaceMovement = "1", "0"
CVarBox("CenturionGamePadPanel", "CenturionGamePadFollow", "gamepadFollowCamera")

-- a CVar this client does not have greys its box out instead of failing
CVARS.showSwingTimer = nil
CenturionCombatOptionsPanel:Hide() CenturionCombatOptionsPanel:Show()
check("box of a missing cvar is disabled", CenturionSwingTimerCheck:IsEnabled(), nil)
CVARS.showSwingTimer = "0"
CenturionCombatOptionsPanel:Hide() CenturionCombatOptionsPanel:Show()
check("and enabled again with it", CenturionSwingTimerCheck:IsEnabled(), 1)

-- death physics: how many limp bodies and dropped weapons may move at once, 0 is off
Open("CenturionCombatOptionsPanel")
check("death slider shows the setting", CenturionDeathPhysicsSlider:GetValue(), 100)
check("death slider caption", CenturionDeathPhysicsSliderText:GetText(), "Death Physics: |cffffffff100%|r")
check("death slider low end", CenturionDeathPhysicsSliderLow:GetText(), "Off")
check("showing the death slider does not write", CVARS.ragdollDeaths, "1")
CenturionDeathPhysicsSlider:SetValue(35)
check("death slider writes a share", CVARS.ragdollDeaths, "0.35")
CenturionDeathPhysicsSlider:SetValue(0)
check("death slider turns it off", CVARS.ragdollDeaths, "0.00")
check("death slider says off", CenturionDeathPhysicsSliderText:GetText(), "Death Physics: |cffffffffOff|r")
if CenturionCrunchSlider then
    local _, _, _, x, y = CenturionDeathPhysicsSlider:GetPoint(1)
    local _, _, _, crunchX, crunchRow = CenturionCrunchSlider:GetPoint(1)
    check("it sits beside Crunch", x > crunchX + 165, true)
    check("in the same row", y, crunchRow)
end
do
    local hits = CenturionCombatOptionsPanel.sections.crunch
    local _, _, _, _, top = hits:GetPoint(1)
    check("and ends inside the panel", top - hits.used >= -412, true)
end

-- Edit Mode button
Open("CenturionOptionsPanel")
InterfaceOptionsFrame.shown = true
CenturionOptionsEditMode:Click()
check("Edit Mode button opens Edit Mode", EDIT_MODE_OPENED, true)
check("and puts the options window away", InterfaceOptionsFrame:IsShown(), false)

-- cloth and hair: 0 is off, and it says so
Open("CenturionGraphicsPacksPanel")
check("cloth slider shows the setting", CenturionClothPhysicsSlider:GetValue(), 50)
check("cloth slider caption", CenturionClothPhysicsSliderText:GetText(), "Swing: |cffffffff50%|r")
check("cloth slider low end", CenturionClothPhysicsSliderLow:GetText(), "Off")
CenturionClothPhysicsSlider:SetValue(0)
check("cloth slider turns it off", CVARS.clothPhysics, "0.00")
check("cloth slider says off", CenturionClothPhysicsSliderText:GetText(), "Swing: |cffffffffOff|r")
CenturionClothPhysicsSlider:SetValue(100)
check("cloth slider goes to full", CVARS.clothPhysics, "1.00")
-- body shape: only the movement; the size belongs to the character
check("jiggle slider shows the setting", CenturionBodyJiggleSlider:GetValue(), 50)
CenturionBodyJiggleSlider:SetValue(0)
check("jiggle slider turns it off", CVARS.bodyJiggle, "0.00")
check("jiggle slider says off", CenturionBodyJiggleSliderText:GetText(), "Body jiggle: |cffffffffOff|r")
-- battle wear
check("wear slider shows the setting", CenturionBattleWearSlider:GetValue(), 50)
CenturionBattleWearSlider:SetValue(0)
check("wear slider turns it off", CVARS.battleWear, "0.00")
check("wear slider says off", CenturionBattleWearSliderText:GetText(), "Battle Wear: |cffffffffOff|r")
CenturionBattleWearSlider:SetValue(100)
check("wear slider goes to full", CVARS.battleWear, "1.00")
check("blood spray box shows the setting", CenturionBloodSprayCheck:GetChecked() and true or false, true)
CenturionBloodSprayCheck:SetChecked(false) CenturionBloodSprayCheck:GetScript("OnClick")(CenturionBloodSprayCheck)
check("blood spray box turns it off", CVARS.bloodSpray, "0")
check("and leaves the wear alone", CVARS.battleWear, "1.00")
CenturionBloodSprayCheck:SetChecked(true) CenturionBloodSprayCheck:GetScript("OnClick")(CenturionBloodSprayCheck)
check("blood spray box turns it on", CVARS.bloodSpray, "1")

-- crunch: how heavy a big hit feels, 0 is off
Open("CenturionCombatOptionsPanel")
check("crunch slider shows the setting", CenturionCrunchSlider:GetValue(), 40)
check("crunch slider caption", CenturionCrunchSliderText:GetText(), "Crunch: |cffffffff40%|r")
check("crunch slider low end", CenturionCrunchSliderLow:GetText(), "Off")
check("showing the crunch slider does not write", CVARS.crunch, "0.4")
CenturionCrunchSlider:SetValue(0)
check("crunch slider turns it off", CVARS.crunch, "0.00")
check("crunch slider says off", CenturionCrunchSliderText:GetText(), "Crunch: |cffffffffOff|r")
CenturionCrunchSlider:SetValue(100)
check("crunch slider goes to full", CVARS.crunch, "1.00")

-- graphics packs
Open("CenturionGraphicsPacksPanel")
check("pack 1 on", CenturionGraphicsPack1:GetChecked(), 1)
check("pack 2 off", CenturionGraphicsPack2:GetChecked(), nil)
check("pack 3 on", CenturionGraphicsPack3:GetChecked(), 1)
for _, index in ipairs({ 1, 2, 3, 4, 6, 7, 8, 9 }) do
    check("pack box " .. index, type(_G["CenturionGraphicsPack" .. index]), "table")
end
ClickCheck(CenturionGraphicsPack2)
check("pack 2 switched on", PACKS.active, 7)
check("pack status text", CenturionGraphicsPacksStatus:GetText(), "3 packs")

-- diminishing returns (Unit Frames)
Open("CenturionUnitFrameOptionsPanel")
DiminishStandaloneDB = { greyOut = true, iconSize = 30, spacing = 4 }
CenturionUnitFrameOptionsPanel:Hide() CenturionUnitFrameOptionsPanel:Show()
check("grey-out box shows the setting", CenturionPvPDiminishGrey:GetChecked(), 1)
check("size slider shows the setting", CenturionPvPDiminishSize:GetValue(), 30)
check("spacing slider shows the setting", CenturionPvPDiminishSpacing:GetValue(), 4)
check("showing a slider does not write", DIMINISH_REFRESHES, 0)
ClickCheck(CenturionPvPDiminishGrey)
CenturionPvPDiminishSize:SetValue(40)
CenturionPvPDiminishSpacing:SetValue(6)
check("grey-out written", DiminishStandaloneDB.greyOut, false)
check("size written", DiminishStandaloneDB.iconSize, 40)
check("spacing written", DiminishStandaloneDB.spacing, 6)
check("icons refreshed on each change", DIMINISH_REFRESHES, 3)
check("the two sliders share a row", select(5, CenturionPvPDiminishSize:GetPoint(1)), select(5, CenturionPvPDiminishSpacing:GetPoint(1)))

-- auction house and presets keep working
Open("CenturionAuctionOptionsPanel")
check("auction box shows the setting", CenturionAuctionAuto:GetChecked(), 1)
ClickCheck(CenturionAuctionAuto)
check("auction box writes", AUCTION.auto, false)
CenturionAuctionPages:SetValue(5)
check("auction slider writes", AUCTION.maxPages, 5)
Open("CenturionInterfaceOptionsPanel")
check("presets page name", CenturionInterfaceOptionsPanel.name, "Presets")
ClickCheck(CenturionInterfaceMacroGlobals)
check("macro box writes", MACRO_GLOBALS, true)
CenturionInterfaceApplyNow:Click()
check("apply now", DEFAULTS_APPLIED, "now")
CenturionInterfaceApplyNextLogin:Click()
check("apply at next login", DEFAULTS_APPLIED, "next")

-- gamepad sliders
Open("CenturionGamePadPanel")
CenturionGamePadCamera:SetValue(2)
check("camera speed written", CVARS.gamepadCameraSpeed, "2.00")

-- 5. a section filled by another module -------------------------------------------------
local section = CenturionOptions.Section(CenturionCombatOptionsPanel, "damageMeter", "Damage Meter")
VALUE = false
local box = section:Check("TestDamageMeterCheck", "Enable Damage Meter", nil, function() return VALUE end,
    function(on) VALUE = on end)
ClickCheck(box)
check("a module's own box writes", VALUE, true)
local _, _, _, _, swingY = CenturionCombatOptionsPanel.sections.swingTimer:GetPoint(1)
local _, _, _, _, meterY = section:GetPoint(1)
local _, _, _, _, shotY = CenturionCombatOptionsPanel.sections.autoShot:GetPoint(1)
check("its section sits in its slot, between swing timer and Auto Shot", swingY > meterY and meterY > shotY, true)
check("Auto Shot still ends inside the panel", shotY - CenturionCombatOptionsPanel.sections.autoShot.used >= -412, true)
local _, _, _, _, crunchY = CenturionCombatOptionsPanel.sections.crunch:GetPoint(1)
check("Hits comes after Auto Shot", shotY > crunchY, true)
check("Hits still ends inside the panel", crunchY - CenturionCombatOptionsPanel.sections.crunch.used >= -412, true)

return failures, count
"""


def stock_frame_xml(wow, name):
    sys.path.insert(0, str(wow / "tools/mpqpy"))
    from mpqread import MPQ

    with ExitStack() as stack:
        for suffix in ("-3", "-2", ""):
            archive = MPQ(wow / f"clients/centurion/Data/enUS/patch-enUS{suffix}.MPQ")
            stack.callback(archive.f.close)
            if raw := archive.extract("Interface/FrameXML/" + name):
                return raw.decode("utf-8-sig").replace("\r\n", "\n")
    raise FileNotFoundError(name)


def exercise(root, wow):
    ui = root / "WoW/Source/Ui/Centurion"
    modules = ui / "Gameplay/Realm/Modules"
    lua = LuaRuntime()

    def load(path):
        lua.execute(path.read_text(encoding="utf-8-sig").replace("\r\n", "\n"), name="@" + path.name)

    lua.execute(MOCK)
    lua.execute(stock_frame_xml(wow, "InterfaceOptionsFrame.lua"), name="@InterfaceOptionsFrame.lua")
    lua.execute(STOCK_PAGES)
    lua.execute(MODULES)
    # client order: Options, (ComboPoints), GamePadOptions, (QuickKeybind), then the modules
    load(ui / "Options.lua")
    load(ui / "GamePadOptions.lua")
    load(modules / "CENTURION_Options.lua")
    # match music brings its own section; how it follows a match is test_match_music.py's business
    if (modules / "CenturionMatchMusic.lua").exists():
        lua.execute("MATCH_MUSIC, tremove, CenturionMatchMusic_Play = true, table.remove, function() end")
        load(modules / "CenturionMatchMusic.lua")
    lua.execute("FireEvent('PLAYER_LOGIN')")
    failures, count = lua.execute(CHECKS)
    failures = list(failures.values())

    # The modules that need the whole game around them: at least they must compile, and they
    # must not name what the redesign removed.
    loadstring = lua.eval("loadstring")
    removed = ("CenturionControlOptionsPanel", "CenturionPvPOptionsPanel", "CenturionAutoRangedCombatCheck",
               "CenturionIconSnapCheck, \"BOTTOMLEFT\"")
    for relative in ("ComboPoints.lua", "QuickKeybind.lua", "Gameplay/Nameplates/Nameplates.lua",
                     "Gameplay/Nameplates/PlayerCastBar.lua", "Gameplay/CharacterPane/ExpandedCharacterPane.lua"):
        source = (ui / relative).read_text(encoding="utf-8-sig").replace("\r\n", "\n")
        count += 1
        compiled = loadstring(source, "@" + relative)
        if not compiled or isinstance(compiled, tuple) and not compiled[0]:
            failures.append(f"{relative} does not compile: {compiled}")
        for name in removed:
            count += 1
            if name in source:
                failures.append(f"{relative} still names {name}")

    for failure in failures:
        print("FAIL", failure)
    print(f"{count - len(failures)} of {count} checks passed")
    return not failures


if __name__ == "__main__":
    ok = exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
    sys.exit(0 if ok else 1)
