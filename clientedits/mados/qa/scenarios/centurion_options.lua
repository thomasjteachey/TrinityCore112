-- The options pages, Interface and Video: the list is in the designed order, every page opens,
-- everything on it sits inside the panel without overlapping, and every control of ours still
-- reads and writes its setting. Each change is put back.
--
--   run_qa.ps1 -Exe <QA exe> -Scenario scenarios\centurion_options.lua
--
-- Pass: the log ends with "OPT RESULT ... 0 failed". One screenshot per page: look at them
-- for cut-off text, which the script can only guess at ("OPT WARN").

local passed, failed = 0, 0

local function Log(text)
    table.insert(MadosSelfTestLog, "OPT " .. text)
end

local function Check(what, got, want)
    if got == want then
        passed = passed + 1
        Log("PASS " .. what)
    else
        failed = failed + 1
        Log("FAIL " .. what .. ": got " .. tostring(got) .. ", want " .. tostring(want))
    end
end

-- A step that throws is a failure with its message, not a silent stop.
local function Step(name, body)
    _G[name] = function(...)
        local ok, problem = pcall(body, ...)
        if not ok then
            failed = failed + 1
            Log("FAIL " .. name .. " stopped: " .. tostring(problem))
        end
    end
end

local function Value(expression)
    local read, problem = loadstring("return " .. expression)
    if not read then error(problem) end
    return read()
end

local function IsOn(value)
    return value == true or value == 1 or value == "1"
end

-- ------------------------------------------------------------------ pages and the list
Step("OptOpen", function(name)
    local page = _G[name]
    if not page then Check(name .. " exists", false, true) return end
    if not page.videoPage and not InterfaceOptionsFrame:IsShown() then InterfaceOptionsFrame_Show() end
    if CenturionOptions and CenturionOptions.Open then
        CenturionOptions.Open(page)
    else
        InterfaceOptionsFrame_OpenToCategory(page)
    end
    Check(name .. " is the page shown",
        ((page.videoPage and VideoOptionsFrame.panelContainer or InterfaceOptionsFramePanelContainer).displayedPanel == page
            and page:IsVisible()) and true or false, true)
end)

Step("OptGone", function(name)
    Check(name .. " is gone", _G[name], nil)
end)

-- want: the rows, joined by "|"; a page under another one starts with ">"
Step("OptList", function(want)
    local function Rows(buttons)
        local rows = {}
        for _, button in ipairs(buttons) do
            if button:IsShown() and button.element then
                rows[#rows + 1] = (button.element.parent and ">" or "") .. tostring(button.element.name)
            end
        end
        return table.concat(rows, "|")
    end
    Check("Interface list", Rows(InterfaceOptionsFrameCategories.buttons), want)
    Log("rows there is room for: " .. #InterfaceOptionsFrameCategories.buttons)
    Log("Video list: " .. Rows(VideoOptionsFrameCategoryFrame.buttons))
end)

-- ------------------------------------------------------------------ layout
-- Where a region sits on screen. Not GetWidth: for a font string sized by its anchors that is the
-- width of its text on one line.
local function Rect(region)
    local left, bottom, right, top = region:GetLeft(), region:GetBottom(), region:GetRight(), region:GetTop()
    if not left or not bottom or not right or not top then return end
    return { l = left, r = right, b = bottom, t = top }
end

local function Union(a, b)
    if not a then return b end
    if not b then return a end
    return { l = math.min(a.l, b.l), r = math.max(a.r, b.r), b = math.min(a.b, b.b), t = math.max(a.t, b.t) }
end

-- The part of a font string its text covers. Also says when the text does not fit it.
local function TextRect(text, warnings)
    local words = text:GetText()
    if not words or words == "" or not text:IsVisible() then return end
    local rect = Rect(text)
    if not rect then return end
    local width, height = rect.r - rect.l, rect.t - rect.b
    local needs = text:GetStringWidth() or 0
    if needs > width + 1 then
        -- wrapped text: enough lines for it?
        local _, lineHeight = text:GetFont()
        local lines = math.max(1, math.floor(height / (lineHeight or 12) + 0.25))
        if needs > width * lines then
            warnings[#warnings + 1] = ("text may be cut off (needs %d px, has %d x %d line(s)): %s"):format(
                needs, width, lines, words:sub(1, 40))
        end
    elseif text:GetJustifyH() == "LEFT" then
        rect.r = rect.l + needs
    end
    return rect
end

local function Labels(frame, warnings)
    local rect
    for _, region in ipairs({ frame:GetRegions() }) do
        if region:GetObjectType() == "FontString" then
            rect = Union(rect, TextRect(region, warnings))
        end
    end
    return rect
end

local function Shrink(rect, x, top, bottom)
    if not rect then return end
    return { l = rect.l + x, r = rect.r - x, t = rect.t - top, b = rect.b + (bottom or top) }
end

-- Every control and every piece of text on a page, each with the rectangle it covers.
local function Collect(frame, items, warnings)
    for _, region in ipairs({ frame:GetRegions() }) do
        if region:GetObjectType() == "FontString" then
            local rect = TextRect(region, warnings)
            if rect then
                items[#items + 1] = { rect = rect, what = '"' .. region:GetText():sub(1, 30) .. '"' }
            end
        end
    end
    for _, child in ipairs({ frame:GetChildren() }) do
        if child:IsVisible() then
            local kind, name = child:GetObjectType(), child:GetName()
            if name and _G[name .. "Middle"] and _G[name .. "Button"] then
                -- a drop-down: its frame is wider and taller than the box it draws
                items[#items + 1] = { rect = Shrink(Rect(child), 17, 3, 6), what = name }
            elseif kind == "CheckButton" then
                -- the box art has a few pixels of air around it
                items[#items + 1] = { rect = Union(Shrink(Rect(child), 4, 4), Labels(child, warnings)), what = name or "box" }
            elseif kind == "Button" and name and name:find("Tab%d+$") then
                -- tabs share the slanted ends of their art
                items[#items + 1] = { rect = Shrink(Rect(child), 10, 0), what = name }
            elseif kind == "Slider" or kind == "Button" or kind == "EditBox" then
                items[#items + 1] = { rect = Union(Rect(child), Labels(child, warnings)), what = name or kind }
            else
                Collect(child, items, warnings)
            end
        end
    end
end

Step("OptFit", function(name)
    local page = _G[name]
    local bounds = Rect(page)
    local items, warnings = {}, {}
    Collect(page, items, warnings)
    local outside, overlaps = {}, {}
    for i, item in ipairs(items) do
        local r = item.rect
        if r then
            if r.l < bounds.l - 1 or r.r > bounds.r + 1 or r.b < bounds.b - 1 or r.t > bounds.t + 1 then
                outside[#outside + 1] = ("%s (%d,%d to %d,%d of %d x %d)"):format(item.what,
                    r.l - bounds.l, bounds.t - r.t, r.r - bounds.l, bounds.t - r.b,
                    bounds.r - bounds.l, bounds.t - bounds.b)
            end
            for j = i + 1, #items do
                local o = items[j].rect
                if o then
                    local w = math.min(r.r, o.r) - math.max(r.l, o.l)
                    local h = math.min(r.t, o.t) - math.max(r.b, o.b)
                    if w > 3 and h > 3 then
                        overlaps[#overlaps + 1] = ("%s over %s by %d x %d"):format(item.what, items[j].what, w, h)
                    end
                end
            end
        end
    end
    Log(("%s: %d item(s), page %d x %d"):format(name, #items, bounds.r - bounds.l, bounds.t - bounds.b))
    Check(name .. " has things on it", #items > 0, true)
    Check(name .. " keeps everything inside the panel", table.concat(outside, "; "), "")
    Check(name .. " has nothing overlapping", table.concat(overlaps, "; "), "")
    for _, warning in ipairs(warnings) do
        Log("WARN " .. name .. " " .. warning)
    end
end)

-- ------------------------------------------------------------------ controls
-- A box: it shows its setting, a click flips the setting, the box reads the new value back
-- and a second click restores it. expression: Lua for the setting's value.
-- greyOk: a box that is greyed out here (the gamepad boxes without a gamepad) is only read.
Step("OptBox", function(name, expression, greyOk)
    local box = _G[name]
    if not box then Check(name .. " exists", false, true) return end
    local function Setting() return IsOn(Value(expression)) end
    local function Shown() return box:GetChecked() and true or false end
    local function Click()
        local was = Shown()
        box:Click()
        if Shown() == was then
            -- :Click() did nothing here: do what a click does
            Log("NOTE " .. name .. ": Click() left the box as it was, running its OnClick by hand")
            box:SetChecked(not was)
            box:GetScript("OnClick")(box, "LeftButton")
        end
    end
    local before = Setting()
    Check(name .. " shows its setting", Shown(), before)
    if not box:IsEnabled() or box:IsEnabled() == 0 then
        if greyOk then
            Log("NOTE " .. name .. " is greyed out here: read only")
        else
            Check(name .. " can be clicked", false, true)
        end
        return
    end
    Click()
    Check(name .. " click changes the setting", Setting(), not before)
    if box.Load then box:Load() end
    Check(name .. " reads the new value", Shown(), not before)
    Click()
    Check(name .. " second click puts it back", Setting(), before)
end)

local function Near(a, b)
    return type(a) == "number" and type(b) == "number" and math.abs(a - b) < 0.011
end

Step("OptSlider", function(name, expression)
    local slider = _G[name]
    if not slider then Check(name .. " exists", false, true) return end
    local function Setting() return tonumber(Value(expression)) end
    local before = Setting()
    local low, high = slider:GetMinMaxValues()
    local step = slider:GetValueStep()
    if not step or step == 0 then step = 1 end
    Check(name .. " shows its setting", Near(slider:GetValue(), before), true)
    local target = before + step
    if target > high then target = before - step end
    slider:SetValue(target)
    Check(name .. " moving it changes the setting", Near(Setting(), target), true)
    if slider.Load then slider:Load() end
    Check(name .. " reads the new value", Near(slider:GetValue(), target), true)
    slider:SetValue(before)
    Check(name .. " moved back", Near(Setting(), before), true)
end)

Step("OptDrop", function(name, expression)
    local drop = _G[name]
    if not drop then Check(name .. " exists", false, true) return end
    -- opens the menu and clicks the first row that match() accepts
    local function Pick(match)
        CloseDropDownMenus()
        ToggleDropDownMenu(1, nil, drop)
        for index = 1, DropDownList1.numButtons or 0 do
            local row = _G["DropDownList1Button" .. index]
            if row and row:IsShown() and match(row) then
                local value, text = row.value, row:GetText()
                row:Click()
                CloseDropDownMenus()
                return value, text
            end
        end
        CloseDropDownMenus()
    end
    local before = Value(expression)
    local value, text = Pick(function(row) return row.value ~= before end)
    if value == nil then Check(name .. " has another choice", false, true) return end
    Check(name .. " picking a row changes the setting", Value(expression), value)
    Check(name .. " shows the row picked", UIDropDownMenu_GetText(drop), text)
    Pick(function(row) return row.value == before end)
    Check(name .. " put back", Value(expression), before)
end)

-- ------------------------------------------------------------------ graphics packs
local PACKS = { 1, 6, 3, 2, 8, 4, 7, 9 }
local packBefore

local function PackOn(selection, index)
    return math.floor(selection / 2 ^ (index - 1)) % 2 == 1
end

Step("OptPacks", function()
    if not CenturionGetGraphicsPacks then Check("graphics packs in this client", false, true) return end
    local active, message, requested = CenturionGetGraphicsPacks()
    requested = requested or active
    Log("packs: active " .. tostring(active) .. ", requested " .. tostring(requested) .. ", status " .. tostring(message))
    local boxes = 0
    for _, index in ipairs(PACKS) do
        local box = _G["CenturionGraphicsPack" .. index]
        if box then
            boxes = boxes + 1
            Check("pack " .. index .. " box shows its state", box:GetChecked() and true or false, PackOn(requested, index))
        end
    end
    Check("pack boxes on the page", boxes >= 6, true)
end)

-- First call flips one pack, the second (once the client has applied it) flips it back.
Step("OptPackFlip", function(index)
    local box = _G["CenturionGraphicsPack" .. index]
    if not box then Check("pack " .. index .. " box exists", false, true) return end
    local active, _, requested = CenturionGetGraphicsPacks()
    requested = requested or active
    Check("pack " .. index .. " box can be clicked", (box:IsEnabled() and box:IsEnabled() ~= 0) and true or false, true)
    local was = PackOn(requested, index)
    if packBefore == nil then packBefore = was end
    box:Click()
    local nowActive, message, nowRequested = CenturionGetGraphicsPacks()
    nowRequested = nowRequested or nowActive
    Log("pack " .. index .. " after the click: requested " .. tostring(nowRequested) .. ", status " .. tostring(message))
    Check("pack " .. index .. " click asks the client for the change", PackOn(nowRequested, index), not was)
end)

Step("OptPackBack", function(index)
    local active, _, requested = CenturionGetGraphicsPacks()
    Check("pack " .. index .. " is back as it was", PackOn(requested or active, index), packBefore)
end)

-- ------------------------------------------------------------------ the rest
Step("OptEditMode", function()
    CenturionOptionsEditMode:Click()
    Check("Edit Mode button closes the options", InterfaceOptionsFrame:IsShown() and true or false, false)
    Check("Edit Mode button opens Edit Mode", CenturionEditModeOverlays:IsShown() and true or false, true)
end)

-- The Gamepad page greys its other controls out while the gamepad is off: switch it on for the
-- checks (true), then back to what it was (false).
local gamepadWas
Step("OptGamepad", function(on)
    if on then
        gamepadWas = GetCVar("gamepadEnabled")
        SetCVar("gamepadEnabled", "1")
    else
        SetCVar("gamepadEnabled", gamepadWas)
        Check("gamepad switch is back as it was", GetCVar("gamepadEnabled"), gamepadWas)
    end
    CenturionGamePadPanel.Refresh()
end)

-- Opens a Video page by its row, the way a player does.
Step("OptVideo", function(name, row)
    if InterfaceOptionsFrame:IsShown() then HideUIPanel(InterfaceOptionsFrame) end
    if not VideoOptionsFrame:IsShown() then VideoOptionsFrame:Show() end
    for _, button in ipairs(VideoOptionsFrameCategoryFrame.buttons) do
        if button:IsShown() and button.element and button.element.name == row then
            button:Click()
            Check("Video > " .. row .. " opens", (button.element == _G[name] and button.element:IsVisible()) and true or false, true)
            return
        end
    end
    Check("Video has the page " .. row, false, true)
end)

-- Defaults on one page: it resets a setting that moved there and one of ours, and no other page's.
Step("OptDefaults", function()
    local was = { GetCVar("screenEdgeFlash"), GetCVar("centurionOutline"), GetCVar("colorblindMode") }
    local function Other(name) return GetCVarDefault(name) == "1" and "0" or "1" end
    SetCVar("colorblindMode", Other("colorblindMode"))
    SetCVar("centurionOutline", Other("centurionOutline"))
    InterfaceOptionsDisplayPanel:refresh()
    if GetCVar("screenEdgeFlash") == GetCVarDefault("screenEdgeFlash") then InterfaceOptionsDisplayPanelScreenEdgeFlash:Click() end
    Check("screen edge flash changed", GetCVar("screenEdgeFlash"), Other("screenEdgeFlash"))
    local kept = GetCVar("autoLootDefault")
    InterfaceOptionsFrame_SetCurrentToDefaults()
    Check("Defaults resets the page's stock box", GetCVar("screenEdgeFlash"), GetCVarDefault("screenEdgeFlash"))
    Check("Defaults resets our box", GetCVar("centurionOutline"), GetCVarDefault("centurionOutline"))
    Check("Defaults leaves Accessibility alone", GetCVar("colorblindMode"), Other("colorblindMode"))
    Check("Defaults leaves Controls alone", GetCVar("autoLootDefault"), kept)
    SetCVar("screenEdgeFlash", was[1]) SetCVar("centurionOutline", was[2]) SetCVar("colorblindMode", was[3])
    InterfaceOptionsOptionsFrame_RefreshCategories()
end)

Step("OptResult", function()
    Log(("RESULT %d passed, %d failed"):format(passed, failed))
end)

-- ------------------------------------------------------------------ the run
local LIST = "Controls|>Mouse|>Camera|>Gamepad|>Gamepad Bindings|Combat|>Timers and Meters|>Combat Text|Action Bars|"
    .. "Unit Frames|>Buffs and Debuffs|>Combo Points and DR|Nameplates|>Names|Display|"
    .. (CenturionCharacterScreenOptionsPanel and ">Character Screen|" or "") .. "Quests and Map|PvP|"
    .. "Chat and Social|Auction House|Accessibility|Help|Presets"
local NAMEPLATES = "CENTURION_FOREVER_NAMEPLATES"
local AUCTION = "CenturionAutoAuction_Options.Get('%s')"
local DIMINISH = "(DiminishStandaloneDB and DiminishStandaloneDB.%s)"

local steps = { {"wait", 12} }
local function Run(code) steps[#steps + 1] = {"run", code} end
local function Wait(seconds) steps[#steps + 1] = {"wait", seconds} end
local function Shot(label) steps[#steps + 1] = {"shot", label} end
local function Page(name, label)
    Run("OptOpen('" .. name .. "')")
    Wait(0.7)
    Run("OptFit('" .. name .. "')")
    Shot(label)
end
local function Box(name, expression, greyOk)
    Run(("OptBox('%s', [[%s]]%s)"):format(name, expression, greyOk and ", true" or ""))
end
local function CVarBox(name, cvar, greyOk)
    Box(name, "GetCVar('" .. cvar .. "')", greyOk)
end
local function Slider(name, expression)
    Run(("OptSlider('%s', [[%s]])"):format(name, expression))
end
local function Drop(name, expression)
    Run(("OptDrop('%s', [[%s]])"):format(name, expression))
end

for _, name in ipairs({ "CenturionOptionsPanel", "CenturionCooldownViewerOptionsPanel", "CenturionAccessPressAndHoldCastingCheck" }) do
    Run("OptGone('" .. name .. "')")
end

-- Controls and the pages under it
Page("InterfaceOptionsControlsPanel", "Controls")
Run("OptList('" .. LIST .. "')")
CVarBox("InterfaceOptionsControlsPanelAutoLootCorpse", "autoLootDefault")
CVarBox("CenturionInteractOnLeftClickCheck", "interactOnLeftClick")
Page("InterfaceOptionsMousePanel", "Mouse")
Page("InterfaceOptionsCameraPanel", "Camera")
CVarBox("CenturionSolidZoomCheck", "centurionSolidZoom")

-- Gamepad. "Turn with the camera" stays greyed out while "Turn and run toward the stick" is on.
Page("CenturionGamePadPanel", "Gamepad")
CVarBox("CenturionGamePadEnable", "gamepadEnabled")
Run("OptGamepad(true)")
Wait(0.5)
CVarBox("CenturionGamePadFace", "gamepadFaceMovement")
CVarBox("CenturionGamePadFollow", "gamepadFollowCamera", true)
CVarBox("CenturionGamePadInvert", "gamepadInvertY")
CVarBox("CenturionGamePadHUDCheck", "gamepadHUD")
for _, pair in ipairs({ { "CenturionGamePadCamera", "gamepadCameraSpeed" }, { "CenturionGamePadCursor", "gamepadCursorSpeed" },
    { "CenturionGamePadLeftDead", "gamepadLeftDeadzone" }, { "CenturionGamePadRightDead", "gamepadRightDeadzone" } }) do
    Slider(pair[1], "GetCVar('" .. pair[2] .. "')")
end
Run("OptGamepad(false)")
Page("CenturionGamePadButtonsPanel", "Gamepad Bindings")

-- Combat and the pages under it
Page("InterfaceOptionsCombatPanel", "Combat")
CVarBox("InterfaceOptionsCombatPanelAutoRange", "autoRangedCombat")
CVarBox("CenturionRightClickAutoShotCheck", "rightClickAutoShot")
Box("InterfaceOptionsControlsPanelStickyTargeting", "GetCVar('deselectOnClick') == '0'") -- the setting is the other way round
CVarBox("InterfaceOptionsDisplayPanelPlayAggroSounds", "threatPlaySounds")
CVarBox("CenturionLossOfControlCheck", "lossOfControl")
Page("CenturionCombatOptionsPanel", "Timers and Meters")
CVarBox("CenturionCooldownViewerEnableCheck", "cooldownViewerEnabled")
CVarBox("CenturionSwingTimerCheck", "showSwingTimer")
CVarBox("CenturionDamageMeterCheck", "damageMeterEnabled")
Page("InterfaceOptionsCombatTextPanel", "Combat Text")
Page("InterfaceOptionsActionBarsPanel", "Action Bars")

-- Unit Frames and the pages under it
Page("InterfaceOptionsUnitFramePanel", "Unit Frames")
CVarBox("InterfaceOptionsCombatPanelTargetOfTarget", "showTargetOfTarget")
CVarBox("InterfaceOptionsCombatPanelEnemyCastBarsOnPortrait", "showTargetCastbar")
Box("CenturionForeverPlayerCastBarCheck", "type(" .. NAMEPLATES .. ") ~= 'table' or " .. NAMEPLATES .. ".playerCastBar ~= false")
CVarBox("InterfaceOptionsStatusTextPanelPlayer", "playerStatusText")
Page("InterfaceOptionsBuffsPanel", "Buffs and Debuffs")
Page("CenturionUnitFrameOptionsPanel", "Combo Points and DR")
Drop("CenturionComboPointsDropDown",
    "(CENTURION_COMBO_POINTS == 'character' or CENTURION_COMBO_POINTS == 'target') and CENTURION_COMBO_POINTS or 'dynamic'")
Box("CenturionPvPDiminishGrey", DIMINISH:format("greyOut"))
Slider("CenturionPvPDiminishSize", DIMINISH:format("iconSize") .. " or 24")
Slider("CenturionPvPDiminishSpacing", DIMINISH:format("spacing") .. " or 2")

-- Nameplates, Names
Page("CenturionNameplateOptionsPanel", "Nameplates")
Box("CenturionForeverNameplatesCheck", "type(" .. NAMEPLATES .. ") ~= 'table' or " .. NAMEPLATES .. ".enabled ~= false")
Drop("CenturionForeverNameplatesStyle", NAMEPLATES .. " and " .. NAMEPLATES .. ".style or 'thin'")
Drop("CenturionForeverNameplatesSize", NAMEPLATES .. " and " .. NAMEPLATES .. ".size or 'small'")
CVarBox("InterfaceOptionsCombatPanelNameplateClassColors", "ShowClassColorInNameplate")
CVarBox("InterfaceOptionsNamesPanelUnitNameplatesEnemies", "nameplateShowEnemies")
Page("InterfaceOptionsNamesPanel", "Names")
CVarBox("CenturionNameTagsCheck", "centurionNameTags")

-- Display
Page("InterfaceOptionsDisplayPanel", "Display")
CVarBox("CenturionOutlineCheck", "centurionOutline")
CVarBox("CenturionGearPaintOthers", "gearPaintShowOthers")
Box("CenturionExpandedCharacterPaneCheck", "CENTURION_FOREVER_PANE_ENABLED")
CVarBox("InterfaceOptionsFeaturesPanelPreviewTalentChanges", "previewTalents")
CVarBox("InterfaceOptionsHelpPanelEnhancedTooltips", "UberTooltips")
Run("OptDefaults()")

if CenturionCharacterScreenOptionsPanel then Page("CenturionCharacterScreenOptionsPanel", "Character Screen") end
Page("InterfaceOptionsObjectivesPanel", "Quests and Map")
CVarBox("InterfaceOptionsDisplayPanelShowClock", "showClock")
Page("CenturionMatchOptionsPanel", "PvP")
CVarBox("CenturionKillCamCheck", "killCam")
for box, cvar in pairs({ CenturionVictoryPodiumCheck = "victoryPodium", CenturionPlayOfTheGameCheck = "playOfTheGame",
    CenturionMatchMusicCheck = "matchMusic", CenturionKillAnnouncerCheck = "killAnnouncer" }) do
    if _G[box] then CVarBox(box, cvar) end
end
Page("InterfaceOptionsSocialPanel", "Chat and Social")
CVarBox("InterfaceOptionsControlsPanelBlockTrades", "blockTrades")

-- Auction House
Page("CenturionAuctionOptionsPanel", "Auction House")
for _, pair in ipairs({ { "CenturionAuctionAuto", "auto" }, { "CenturionAuctionPanel", "panel" },
    { "CenturionAuctionGear", "gearOnly" }, { "CenturionAuctionNormalize", "normalize" },
    { "CenturionAuctionVerbose", "verbose" } }) do
    Box(pair[1], AUCTION:format(pair[2]))
end
Drop("CenturionAuctionDuration", AUCTION:format("duration") .. " or 1")
Slider("CenturionAuctionUndercutBid", AUCTION:format("undercutBid"))
Slider("CenturionAuctionPages", AUCTION:format("maxPages"))

Page("CenturionAccessibilityOptionsPanel", "Accessibility")
CVarBox("InterfaceOptionsDisplayPanelColorblindMode", "colorblindMode")
Page("InterfaceOptionsHelpPanel", "Help")
CVarBox("InterfaceOptionsHelpPanelShowLuaErrors", "scriptErrors")

-- Presets (its two buttons rewrite the character's settings: not pressed here)
Page("CenturionInterfaceOptionsPanel", "Presets")
Box("CenturionInterfaceMacroGlobals", "ClassBoot_IncludeGlobals()")

-- Edit Mode from Display
Run("OptOpen('InterfaceOptionsDisplayPanel')")
Wait(0.7)
Run("OptEditMode()")
Wait(1.5)
Shot("Edit Mode, opened from the options")
Run("SlashCmdList.CENTURIONEDITMODE()")
Wait(1)

-- the Video window
for _, pair in ipairs({ { "VideoOptionsResolutionPanel", "Resolution" }, { "VideoOptionsAdvancedPanel", "Frame Rate" },
    { "VideoOptionsEffectsPanel", "Effects" }, { "VideoOptionsMadosPanel", "Lighting and Distance" },
    { "CenturionGraphicsPacksPanel", "Centurion Graphics" }, { "CenturionEffectsPanel", "Characters and Combat" } }) do
    Run(("OptVideo('%s', '%s')"):format(pair[1], pair[2]))
    Wait(0.7)
    Shot("Video, " .. pair[2])
end
Run("OptFit('CenturionEffectsPanel')")
Slider("CenturionClothPhysicsSlider", "GetCVar('clothPhysics') * 100")
Slider("CenturionBodyJiggleSlider", "GetCVar('bodyJiggle') * 100")
Slider("CenturionBattleWearSlider", "GetCVar('battleWear') * 100")
if CenturionBloodSprayCheck then CVarBox("CenturionBloodSprayCheck", "bloodSpray") end
Slider("CenturionCrunchSlider", "GetCVar('crunch') * 100")
Slider("CenturionDeathPhysicsSlider", "GetCVar('ragdollDeaths') * 100")
Run("OptVideo('CenturionGraphicsPacksPanel', 'Centurion Graphics')")
Wait(0.7)
Run("OptFit('CenturionGraphicsPacksPanel')")
Run("OptPacks()")
CVarBox("CenturionHDFontsCheck", "centurionHDFonts")
CVarBox("CenturionIconSnapCheck", "centurionIconSnap")
CVarBox("CenturionHDPortraitsCheck", "centurionHDPortraits")
-- HD Spells off and on again: the client reloads the pack each time
Run("OptPackFlip(3)")
Wait(12)
Run("OptPackFlip(3)")
Wait(12)
Run("OptPackBack(3) OptPacks()")
Run("VideoOptionsFrame:Hide()")

Run("OptResult()")
steps[#steps + 1] = {"quit"}
MadosSelfTestScenario = steps
