"""Run with python test_centurion_options.py <Mados source root> [wow workspace root].

The options pages without a client: the stock Interface pages, built from the client's own XML and
Lua, then Options.lua, GamePadOptions.lua, CenturionCombatInputOptions.lua and
CENTURION_Options.lua, in Lua 5.1 (lupa) on a frame mock. Checks

  * the pages sit in the list in the designed order, none folded away,
  * every stock setting is on exactly one page, on one that is in the list, and that page's
    Defaults button resets it,
  * every section fits the 413 x 428 panel and no two sections of a column overlap,
  * on the Video pages no label of the first column runs into the second,
  * every control shows its setting and writes it back,
  * Centurion Graphics is a page of the Video window,
  * pages still open by their old names,
  * the other modules that add options still compile.
"""

from contextlib import ExitStack
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

from lupa.lua51 import LuaRuntime

MOCK = r"""
format, gmatch, tinsert, floor, ceil, min, max = string.format, string.gmatch, table.insert, math.floor, math.ceil, math.min, math.max
strlower, gsub, strupper = string.lower, string.gsub, string.upper
function wipe(t) for k in pairs(t) do t[k] = nil end end
local function noop() end
function issecure() return true end
function securecall(fn, ...) return fn(...) end
_G.noop = noop
PlaySound, CloseDropDownMenus, PanelTemplates_SetTab, PanelTemplates_TabResize = noop, noop, noop, noop
PanelTemplates_SetNumTabs, PanelTemplates_UpdateTabs, ToggleDropDownMenu = noop, noop, noop
function HideUIPanel(frame) frame:Hide() end
GameTooltip_Hide = noop
function UIDropDownMenu_EnableDropDown() end
function UIDropDownMenu_DisableDropDown() end
function GetTime() return 0 end
function GetNumBindings() return 0 end
function GetBindingText(command) return command end

CVARS = {
    centurionNameTags = "1", centurionOutline = "1", centurionSolidZoom = "0", centurionHDPortraits = "1",
    centurionHDFonts = "1", centurionIconSnap = "0", sillyMovement = "0", clothPhysics = "0.5", bodyJiggle = "0.5", battleWear = "0.5", bloodSpray = "1", crunch = "0.4", killCam = "0", killAnnouncer = "0",
    victoryPodium = "1", ragdollDeaths = "1", sprayShowOthers = "1", gearPaintShowOthers = "1", showSwingTimer = "0", rightClickAutoShot = "1",
    autoRangedCombat = "1", gamepadEnabled = "1", gamepadFaceMovement = "1", gamepadFollowCamera = "0",
    gamepadInvertY = "0", gamepadHUD = "1", gamepadCameraSpeed = "1.00", gamepadCursorSpeed = "1.20",
    gamepadLeftDeadzone = "0.20", gamepadRightDeadzone = "0.20", gamepadDualSense = "0", gamepadState = "-1",
    gamepadBindings = "A=JUMP;",
}
OUR_CVARS = {} -- any other is one of the game's own
for name in pairs(CVARS) do OUR_CVARS[name] = true end
function GetCVar(name)
    if CVARS[name] == nil then
        if not OUR_CVARS[name] then return "0" end
        error("unknown cvar " .. tostring(name))
    end
    return CVARS[name]
end
function GetCVarBool(name) return GetCVar(name) == "1" end
function GetCVarDefault(name) return "1" end
function GetCVarMin() end
function GetCVarMax() end
function SetCVar(name, value) CVARS[name] = tostring(value) end

-- frames
local methods = {}
local meta = { __index = methods } -- a table: stock code reads getmetatable(frame).__index.Enable
setmetatable(methods, { __index = function(_, key)
    if type(key) == "string" and string.find(key, "^[A-Z]") then return noop end
end })
FRAMES = {}
function CreateFrame(kind, name, parent, template)
    -- frameParent, not parent: the stock list reads a panel's own "parent" field as its category
    local f = setmetatable({ kind = kind, globalName = name, frameParent = parent, template = template, scripts = {},
        shown = true, enabled = true, points = {}, width = 0, height = 0 }, meta)
    table.insert(FRAMES, f)
    if name then
        _G[name] = f
        if template and template:find("CheckButtonTemplate") then _G[name .. "Text"] = CreateFrame("FontString") end
        if template == "OptionsSliderTemplate" then
            for _, part in ipairs({ "Text", "High", "Low" }) do _G[name .. part] = CreateFrame("FontString") end
        end
    end
    return f
end
function methods:GetName() return self.globalName end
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
        if f.shown and f.scripts.OnUpdate and f.kind == "Frame" and not f.globalName then f.scripts.OnUpdate(f, 0.5) end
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
for i = 1, 23 do -- (429 - 8) / 18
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
    local bar = _G[frame.globalName .. "ScrollBar"]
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
-- what the stock pages ask of the game
function BNFeaturesEnabled() return false end
function BNFeaturesEnabledAndConnected() return false end
function GetExistingLocales() return "enUS" end
function GetModifiedClick() return "NONE" end
function SetModifiedClick() end
function SaveBindings() end
function GetCurrentBindingSet() return 1 end
function GetBindingKey() end
function ShowingHelm() return 1 end
function ShowingCloak() return 1 end
ShowHelm, ShowCloak, TimeManager_LoadUI, UnitFrame_Update = noop, noop, noop, noop
function GetActionBarToggles() end
GearManagerToggleButton = CreateFrame("Button", "GearManagerToggleButton")
-- any other stock function a setting calls to show its effect
setmetatable(_G, { __index = function(_, key)
    if type(key) == "string" and key:find("^%u[%w_]*%l[%w_]*$") and not key:find("^Centurion") and not key:find("^InterfaceOptions")
        and not key:find("Frame$") and not key:find("Button$") then
        return noop
    end
end })
GRAY_FONT_COLOR, HIGHLIGHT_FONT_COLOR, NORMAL_FONT_COLOR = { r = 1, g = 1, b = 1 }, { r = 1, g = 1, b = 1 }, { r = 1, g = 1, b = 1 }
Enum = { SoftTargetEnableFlags = { Gamepad = 1, Any = 3 } }
BINDING_NAME_INTERACTTARGET, NOT_BOUND = "Interact With Target", "Not Bound"

VideoOptionsFrame = CreateFrame("Frame", "VideoOptionsFrame")
VideoOptionsFrame.shown = false
VideoOptionsFrame.panelContainer = CreateFrame("Frame", "VideoOptionsFramePanelContainer", VideoOptionsFrame)
VideoOptionsFrame.categoryList = {}
function OptionsFrame_AddCategory(frame, panel) table.insert(frame.categoryList, panel) end
function OptionsFrame_OpenToCategory(frame, name)
    for _, panel in ipairs(frame.categoryList) do
        if panel.name == name then frame.panelContainer.displayedPanel = panel panel:Show() end
    end
    frame:Show()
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
check("list", table.concat(ListRows(), "|"),
    "Controls|  Mouse|  Camera|  Gamepad|  Gamepad Bindings|Combat|  Timers and Meters|  Combat Text|Action Bars|"
    .. "Unit Frames|  Buffs and Debuffs|  Combo Points and DR|Nameplates|  Names|Display|Quests and Map|PvP|"
    .. "Chat and Social|Auction House|Accessibility|Help|Presets")
check("folds Controls away", (function()
    InterfaceOptionsListButton_ToggleSubCategories(InterfaceOptionsFrameCategories.buttons[1])
    return ListRows()[2]
end)(), "Combat")
CenturionOptions.Open("CenturionGamePadPanel")
check("opening a folded page unfolds it", ListRows()[4], "  Gamepad")
check("and shows it", InterfaceOptionsFramePanelContainer.displayedPanel, CenturionGamePadPanel)
for old, page in pairs({ ActionBars = InterfaceOptionsActionBarsPanel, Social = InterfaceOptionsSocialPanel,
    Controls = InterfaceOptionsControlsPanel, Combat = InterfaceOptionsCombatPanel }) do
    InterfaceOptionsFrame_OpenToCategory(old)
    check("opens by its old name: " .. old, InterfaceOptionsFramePanelContainer.displayedPanel, page)
end

-- a page a later module adds lands at the end, or under its parent
local extra = CreateFrame("Frame", "ExtraPage", UIParent)
extra.name, extra.parent = "Extra", "Combat"
CenturionOptions.Register(extra)
check("late page goes under its parent", ListRows()[7], "  Extra")

-- 2. every stock setting has one place ---------------------------------------------------
local inList = {}
for _, button in ipairs(InterfaceOptionsFrameCategories.buttons) do
    if button.shown and button.element then inList[button.element] = true end
end
local stockCount = 0
for _, control in ipairs(STOCK_CONTROLS) do
    local name = control:GetName()
    stockCount = stockCount + 1
    local page, hiddenBy = control, nil
    while page and not inList[page] do
        if not page.shown then hiddenBy = page:GetName() end
        page = page:GetParent()
    end
    check(name .. " is on a page of the list", page ~= nil, true)
    if control ~= InterfaceOptionsSocialPanelConversationMode then -- hidden by the stock page without Battle.net
        check(name .. " is not inside something hidden", hiddenBy, nil)
    end
    if page then
        local owners = 0
        for panel in pairs(inList) do
            for _, owned in ipairs(panel.controls or {}) do
                if owned == control then
                    owners = owners + 1
                    check(name .. " is reset by its own page", panel, page)
                end
            end
        end
        check(name .. " belongs to one page", owners, 1)
        if page == InterfaceOptionsFeaturesPanel then check(name .. " left the Features page", false, true) end
    end
end
check("stock settings found", stockCount > 100, true)
check("Features page is off the list", inList[InterfaceOptionsFeaturesPanel], nil)
check("so is Status Text", inList[InterfaceOptionsStatusTextPanel], nil)
for page, instead in pairs({ [InterfaceOptionsStatusTextPanel] = InterfaceOptionsUnitFramePanel,
    [InterfaceOptionsFeaturesPanel] = InterfaceOptionsDisplayPanel }) do
    InterfaceOptionsFrame_OpenToCategory(page)
    check("an emptied page opens the one that has its settings", InterfaceOptionsFramePanelContainer.displayedPanel, instead)
    InterfaceOptionsFrame_OpenToCategory(page.name)
    check("also by its name", InterfaceOptionsFramePanelContainer.displayedPanel, instead)
end

-- a moved box still does its job, under the label that suits its new page
check("relabelled", InterfaceOptionsCombatPanelNameplateClassColorsText:GetText(), "Class Colors")
check("same event as before", InterfaceOptionsCombatPanelNameplateClassColors.event, "SHOW_CLASS_COLOR_IN_V_KEY")
check("tooltip kept", InterfaceOptionsCombatPanelNameplateClassColors.tooltipText, OPTION_TOOLTIP_SHOW_CLASS_COLOR_IN_V_KEY)
CVARS.colorblindMode = "0"
CenturionAccessibilityOptionsPanel:refresh()
ClickCheck(InterfaceOptionsDisplayPanelColorblindMode)
check("moved box writes", CVARS.colorblindMode, "1")
CenturionAccessibilityOptionsPanel:cancel()
check("Cancel puts it back", CVARS.colorblindMode, "0")
CVARS.rotateMinimap, CVARS.colorblindMode, CVARS.centurionOutline = "0", "0", "0"
InterfaceOptionsObjectivesPanel:default()
check("Defaults resets a moved box", CVARS.rotateMinimap, "1")
check("and nothing of another page", CVARS.colorblindMode, "0")
InterfaceOptionsDisplayPanel:default()
check("Defaults resets a box of ours", CVARS.centurionOutline, "1")

for _, name in ipairs({ "CenturionOptionsPanel", "CenturionControlOptionsPanel", "CenturionPvPOptionsPanel",
    "CenturionAccessPressAndHoldCastingCheck", "CenturionAutoRangedCombatCheck" }) do
    check(name .. " is gone", rawget(_G, name), nil)
end

-- as the modules of the fight and match features ask for their sections (by the pages they knew)
CenturionOptions.Section(CenturionCombatOptionsPanel, "killCam", "Kill cam"):CVarCheck("CenturionKillCamCheck",
    "killCam", "Show the kill cam when you die")
CenturionOptions.Section(CenturionMatchOptionsPanel, "kills", "Your kills"):CVarCheck("CenturionKillAnnouncerCheck",
    "killAnnouncer", "Kill announcer")
for _, item in ipairs({ { "CenturionVictoryPodiumCheck", "victoryPodium" }, { "TestMatchMusic", "victoryPodium" },
    { "TestPlayOfTheGame", "victoryPodium" } }) do
    CenturionOptions.Section(CenturionOptions.home, "match", "In a match"):CVarCheck(item[1], item[2], item[1])
end
CenturionOptions.Section(CenturionOptions.home, "sprays", "Sprays"):CVarCheck("CenturionOptionsSpraysOthers",
    "sprayShowOthers", "Show other players' sprays")
CenturionOptions.Section(CenturionOptions.home, "paint", "Painted armor"):CVarCheck("CenturionGearPaintOthers",
    "gearPaintShowOthers", "Show other players' painted gear")
check("the kill cam is on PvP", CenturionMatchOptionsPanel.sections.killCam ~= nil, true)
check("and not on Timers and Meters", CenturionCombatOptionsPanel.sections.killCam, nil)
check("what a match shows has its own page", CenturionMatchOptionsPanel.sections.match ~= nil, true)
check("and is not on Display", InterfaceOptionsDisplayPanel.sections.match, nil)
check("sprays are on Display, across both columns",
    InterfaceOptionsDisplayPanel.sections.sprays:GetWidth(), 381)
check("and so is painted gear", InterfaceOptionsDisplayPanel.sections.paint:GetWidth(), 381)

-- 3. every page fits the panel ----------------------------------------------------------
local PANEL_HEIGHT, MARGIN = 428, 16
for _, name in ipairs({ "InterfaceOptionsControlsPanel", "InterfaceOptionsCombatPanel", "InterfaceOptionsUnitFramePanel",
    "InterfaceOptionsDisplayPanel", "InterfaceOptionsObjectivesPanel", "InterfaceOptionsHelpPanel",
    "CenturionNameplateOptionsPanel", "CenturionAccessibilityOptionsPanel", "CenturionCombatOptionsPanel",
    "CenturionUnitFrameOptionsPanel", "CenturionMatchOptionsPanel", "CenturionGraphicsPacksPanel", "CenturionEffectsPanel" }) do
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
-- a box's label in the first of two columns ends before the second one starts (6 px a letter)
for _, name in ipairs({ "CenturionGraphicsPacksPanel", "CenturionEffectsPanel" }) do
    local panel = _G[name]
    for _, slot in ipairs(panel.slots) do
        for _, widget in ipairs(slot.column == 1 and panel.widgets or {}) do
            if widget.kind == "CheckButton" and widget:GetParent() == panel.sections[slot.key] then
                local label = _G[widget:GetName() .. "Text"]
                check(name .. ": \"" .. label:GetText() .. "\" stays in its column", 24 + label:GetStringWidth() <= 195, true)
            end
        end
    end
end
check("graphics status line under both columns", select(5, CenturionGraphicsPacksStatus:GetPoint(1)) < -200, true)
check("graphics status line inside the panel", select(5, CenturionGraphicsPacksStatus:GetPoint(1)) - 32 >= -(PANEL_HEIGHT - 30), true)

-- 4. every control reads and writes its setting -----------------------------------------
local function Open(name)
    CenturionOptions.Open(name)
    local window = _G[name].videoPage and VideoOptionsFrame.panelContainer or InterfaceOptionsFramePanelContainer
    check(name .. " opens", window.displayedPanel, _G[name])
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
CVarBox("InterfaceOptionsNamesPanel", "CenturionNameTagsCheck", "centurionNameTags")
CVarBox("CenturionMatchOptionsPanel", "CenturionKillCamCheck", "killCam")
CVarBox("CenturionMatchOptionsPanel", "CenturionKillAnnouncerCheck", "killAnnouncer")
CVarBox("CenturionMatchOptionsPanel", "CenturionVictoryPodiumCheck", "victoryPodium")
CVarBox("CenturionEffectsPanel", "CenturionBloodSprayCheck", "bloodSpray")
CVarBox("InterfaceOptionsDisplayPanel", "CenturionOptionsSpraysOthers", "sprayShowOthers")
CVarBox("InterfaceOptionsDisplayPanel", "CenturionGearPaintOthers", "gearPaintShowOthers")
CVarBox("InterfaceOptionsDisplayPanel", "CenturionOutlineCheck", "centurionOutline")
CVarBox("InterfaceOptionsCameraPanel", "CenturionSolidZoomCheck", "centurionSolidZoom")
CVarBox("CenturionCombatOptionsPanel", "CenturionSwingTimerCheck", "showSwingTimer")
check("swing timer bars told of the change", SWING_REFRESHES, 2)
CVarBox("InterfaceOptionsCombatPanel", "CenturionRightClickAutoShotCheck", "rightClickAutoShot")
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

-- Edit Mode button
Open("InterfaceOptionsDisplayPanel")
InterfaceOptionsFrame.shown = true
CenturionOptionsEditMode:Click()
check("Edit Mode button opens Edit Mode", EDIT_MODE_OPENED, true)
check("and puts the options window away", InterfaceOptionsFrame:IsShown(), false)

-- cloth and hair: 0 is off, and it says so
Open("CenturionEffectsPanel")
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
-- silly movement: off until somebody asks for it
check("silly movement is on this page", CenturionSillyMovementDropDown ~= nil, true)
check("and off", CVARS.sillyMovement, "0")
-- fights: each is a share of the most, and 0 is off
for _, item in ipairs({ { "CenturionBattleWearSlider", "Battle Wear", "battleWear", 50 },
    { "CenturionCrunchSlider", "Crunch", "crunch", 40 }, { "CenturionDeathPhysicsSlider", "Death Physics", "ragdollDeaths", 100 } }) do
    local name, label, cvar, percent = unpack(item)
    local slider, text = _G[name], _G[name .. "Text"]
    local before = CVARS[cvar]
    check(name .. " shows the setting", slider:GetValue(), percent)
    check(name .. " caption", text:GetText(), label .. ": |cffffffff" .. percent .. "%|r")
    check(name .. " low end", _G[name .. "Low"]:GetText(), "Off")
    check(name .. " does not write when shown", CVARS[cvar], before)
    slider:SetValue(35)
    check(name .. " writes a share", CVARS[cvar], "0.35")
    slider:SetValue(0)
    check(name .. " turns it off", CVARS[cvar], "0.00")
    check(name .. " says off", text:GetText(), label .. ": |cffffffffOff|r")
    slider:SetValue(100)
    check(name .. " goes to full", CVARS[cvar], "1.00")
end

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
check("its section sits in its slot, under the swing timer", swingY > meterY, true)

-- 6. the Video window ---------------------------------------------------------------------
check("Centurion Graphics is a Video page", VideoOptionsFrame.categoryList[1], CenturionGraphicsPacksPanel)
check("under that name", CenturionGraphicsPacksPanel.name, "Centurion Graphics")
check("and in that window", CenturionGraphicsPacksPanel:GetParent(), VideoOptionsFrame.panelContainer)
check("Characters and Combat comes after it", VideoOptionsFrame.categoryList[2], CenturionEffectsPanel)
check("in the same window", CenturionEffectsPanel:GetParent(), VideoOptionsFrame.panelContainer)
CVARS.clothPhysics, CVARS.crunch = "0.25", "0.25"
CenturionEffectsPanel:default()
check("its Defaults", CVARS.clothPhysics, "1")
check("of every slider", CVARS.crunch, "1")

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


def stock_pages(wow):
    """Lua that builds the stock Interface pages the way InterfaceOptionsPanels.xml does."""
    xml = re.sub(r'\sxmlns(:\w+)?="[^"]*"|\sxsi:\w+="[^"]*"', "", stock_frame_xml(wow, "InterfaceOptionsPanels.xml"))
    out = ["STOCK_CONTROLS = {}"]

    def quote(text):
        return "nil" if text is None else '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'

    def build(node, parent):
        name = (node.get("name") or "").replace("$parent", parent or "") or None
        if node.tag == "FontString":
            out.append(f"do local s = CreateFrame('FontString', {quote(name)}, {parent}) s.isString = true "
                       f"s:SetText(_G[{quote(node.get('text') or '')}]) end")
            return
        out.append(f"CreateFrame({quote(node.tag)}, {quote(name)}, {parent or 'nil'}, {quote(node.get('inherits'))})")
        if node.get("hidden") == "true":
            out.append(f"{name}.shown = false")
        for layer in node.findall("Layers/Layer"):
            for child in layer.findall("FontString"):
                build(child, name)
        for child in node.findall("Frames/*"):
            build(child, name)
        if "CheckButtonTemplate" in (node.get("inherits") or ""):
            out.append(f"{name}:SetScript('OnClick', function(self) InterfaceOptionsPanel_CheckButton_OnClick(self) end)")
        for script in node.findall("Scripts/*"):
            if script.tag not in ("OnLoad", "OnClick", "OnEvent"):
                continue
            body = script.get("function")
            args = {"OnLoad": "self", "OnClick": "self, button", "OnEvent": "self, event, ..."}[script.tag]
            if script.tag == "OnEvent" and "DropDown" in name + (node.get("inherits") or ""):
                continue  # the menus' own set-up needs the whole game
            code = f"{body}({args})" if body else script.text
            out.append(f"{name}:SetScript('{script.tag}', function({args}) {code}\n end)")
        out.append(f"if {name}.scripts.OnLoad then {name}.scripts.OnLoad({name}) end")
        if "self.type = CONTROLTYPE" in (node.findtext("Scripts/OnLoad") or ""):
            out.append(f"table.insert(STOCK_CONTROLS, {name})")

    for node in ET.fromstring(xml):
        # Battle.net and Languages do not register here (no Battle.net, one language)
        if node.tag == "Frame" and node.get("virtual") != "true" and node.get("name") not in (
                "InterfaceOptionsBattlenetPanel", "InterfaceOptionsLanguagesPanel"):
            build(node, None)
    return "\n".join(out)


def start_client(lua, wow):
    """The stock options windows and pages, as they are when Options.lua loads."""
    lua.execute(MOCK)
    lua.execute(stock_frame_xml(wow, "InterfaceOptionsFrame.lua"), name="@InterfaceOptionsFrame.lua")
    lua.execute(stock_frame_xml(wow, "GlobalStrings.lua"), name="@GlobalStrings.lua")
    lua.execute(STOCK_PAGES)
    for name in ("OptionsPanelTemplates.lua", "InterfaceOptionsPanels.lua"):
        lua.execute(stock_frame_xml(wow, name), name="@" + name)
    lua.execute(stock_pages(wow), name="@InterfaceOptionsPanels.xml")
    lua.execute(MODULES)


def exercise(root, wow):
    ui = root / "WoW/Source/Ui/Centurion"
    modules = ui / "Gameplay/Realm/Modules"
    lua = LuaRuntime()

    def load(path):
        lua.execute(path.read_text(encoding="utf-8-sig").replace("\r\n", "\n"), name="@" + path.name)

    start_client(lua, wow)
    # client order: Options, (ComboPoints), GamePadOptions, (QuickKeybind), then the modules
    load(ui / "Options.lua")
    load(ui / "GamePadOptions.lua")
    load(modules / "CenturionCombatInputOptions.lua")
    load(modules / "CENTURION_Options.lua")
    lua.execute("FireEvent('PLAYER_LOGIN') FireEvent('PLAYER_ENTERING_WORLD') RunUpdates()")
    failures, count = lua.execute(CHECKS)
    failures = list(failures.values())

    # The modules that need the whole game around them: at least they must compile, and they
    # must not name what the redesign removed.
    loadstring = lua.eval("loadstring")
    removed = ("CenturionOptionsPanel", "CenturionCooldownViewerOptionsPanel", "CenturionControlOptionsPanel", "CenturionPvPOptionsPanel", "CenturionAutoRangedCombatCheck",
               "CenturionIconSnapCheck, \"BOTTOMLEFT\"")
    for relative in ("ComboPoints.lua", "QuickKeybind.lua", "Gameplay/Nameplates/Nameplates.lua",
                     "Gameplay/Nameplates/PlayerCastBar.lua", "Gameplay/CharacterPane/ExpandedCharacterPane.lua",
                     "Gameplay/Realm/Modules/CenturionButtonVisuals.lua", "Gameplay/Realm/Modules/CenturionDamageMeter.lua",
                     "Gameplay/Realm/Modules/CenturionCooldownViewer.lua", "Gameplay/Realm/Modules/CenturionKillCam.lua",
                     "Gameplay/Realm/Modules/CenturionVictoryPodium.lua", "Gameplay/Realm/Modules/CenturionMatchMusic.lua",
                     "Gameplay/Realm/Modules/CenturionPlayOfTheGame.lua", "Gameplay/Realm/Modules/CenturionCharacterScreen.lua", "Gameplay/Realm/Modules/CenturionSprays.lua",
                     "Gameplay/Realm/Modules/CenturionGearPaint.lua", "Gameplay/Realm/Modules/CenturionKillAnnouncer.lua"):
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
