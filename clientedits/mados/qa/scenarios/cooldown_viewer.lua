-- Cooldown Viewer on the warrior. Run with
--   -Place '1781.2,344.5,-62.2,6.09' -Sql scenarios\cooldown_viewer_setup.sql -TimeoutSeconds 420
-- (Undercity War Quarter, 3 yd in front of the Expert's Training Dummy).
-- The exe must have MadosQASecure (targeting and casting need it): QA-only code from
-- centurion-mados commit 81f5726, on no branch, applied to a throwaway commit for the build.
-- MADOS_DEV_CLIENT_AUTOMATION is defined per source file in Ui/CMakeLists.txt, so put the helper
-- in without the #ifdef or it compiles to nothing. Without it only the fight checks fail.
-- Before the run, copy the staged
-- art D:\mados-forever\art\cooldown-viewer\Interface\Centurion\CooldownViewer\CooldownViewer.tga
-- to <profile>\Interface\Centurion\CooldownViewer\ and to <profile>\Interface\AddOns\MadosSelfTest\.
-- The scenario switches the manager on, tracks Bloodrage and Rend as a buff icon and bars, fights
-- the dummy so cooldowns sweep, then opens the Cooldown Settings window, Edit Mode and the
-- options page. "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict; the screenshots show
-- the look. It ends with a UI reload, checks that the layout "QA" came back from the saved
-- variables, and leaves nothing saved. The reload is in the same run on purpose: other sessions'
-- runs share the profile, and an exe without this feature rewrites the saved variables.
local DUMMY = "Expert's Training Dummy"
local BLOODRAGE, REND, THUNDER_CLAP, BERSERKER_RAGE = 2687, 772, 6343, 18499

local function Log(text)
    table.insert(MadosSelfTestLog, "CDV " .. text)
end

function CDVCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

-- every helper logs its own error, so one mistake does not hide the rest of the run
local function Guard(name, body)
    _G[name] = function(...)
        local ok, problem = pcall(body, ...)
        if not ok then
            Log("ERROR in " .. name .. ": " .. tostring(problem))
        end
    end
end

local M, Category = CenturionCooldownViewer, Enum and Enum.CooldownViewerCategory
local NAMES = { [0] = "Essential", [1] = "Utility", [2] = "TrackedBuff", [3] = "TrackedBar", [4] = "GroupBuff",
    [5] = "SpecAgnosticEssential", [6] = "SpecAgnosticTracked", [7] = "EquipSlotEssential", [8] = "EquipSlotTracked" }

-- the art: loose in Interface\Centurion if the client reads it there, else from this add-on
local artFound
do
    local probe = UIParent:CreateTexture()
    local loose = probe:SetTexture("Interface\\Centurion\\CooldownViewer\\CooldownViewer.tga")
    local addon = probe:SetTexture("Interface\\AddOns\\MadosSelfTest\\CooldownViewer.tga")
    probe:SetTexture(nil)
    -- the log table does not exist yet: CDVStart writes this down
    artFound = ("art: loose %s, add-on %s"):format(tostring(loose), tostring(addon))
    if not loose and addon and CenturionCooldownViewerArt then
        CenturionCooldownViewerArt.path = "Interface\\AddOns\\MadosSelfTest\\"
    end
end

local sounds = 0
hooksecurefunc("PlaySoundFile", function() sounds = sounds + 1 end)

Guard("CDVStart", function()
    Log(artFound)
    local cooldown = EssentialCooldownViewer.frames[1] and EssentialCooldownViewer.frames[1].cooldown or CreateFrame("Cooldown")
    Log(("Cooldown frame: SetSwipeColor %s, SetHideCountdownNumbers %s, MadosQASecure %s"):format(type(cooldown.SetSwipeColor),
        type(cooldown.SetHideCountdownNumbers), type(MadosQASecure)))
    CDVCheck("C_CooldownViewer", type(C_CooldownViewer), "table")
    CDVCheck("client functions", type(CenturionCooldownViewer_GetCategorySet), "function")
    CDVCheck("available for a warrior", C_CooldownViewer.IsCooldownViewerAvailable() and 1 or 0, 1)
    for category = 0, 8 do
        local parts = {}
        for _, id in ipairs(C_CooldownViewer.GetCooldownViewerCategorySet(category, true)) do
            local info = C_CooldownViewer.GetCooldownViewerCooldownInfo(id)
            local spell = info.overrideSpellID or info.spellID
            parts[#parts + 1] = ("%s%s"):format(info.equipSlot and ("slot" .. info.equipSlot) or (GetSpellInfo(spell) or ("?" .. tostring(spell))),
                info.isKnown and "" or "(unlearned)")
        end
        Log(("%s (%d): %s"):format(NAMES[category], #parts, table.concat(parts, ", ")))
    end
    -- a character with nothing saved
    CENTURION_COOLDOWN_VIEWER = nil
    M.Layouts:Load("")
    M.Data:Refresh()
    CDVCheck("starter layout", M.Layouts:GetActiveName(), "Starter Layout")
end)

local function Frames(viewer)
    local list = {}
    for _, frame in ipairs(viewer.frames) do
        if frame.item and frame:IsShown() then
            list[#list + 1] = frame
        end
    end
    return list
end

local function Find(viewer, spellID)
    for _, frame in ipairs(Frames(viewer)) do
        if frame.item.info.spellID == spellID then
            return frame
        end
    end
end

local function Row(spellID, kind)
    for id, item in pairs(M.Data.items) do
        if item.info.spellID == spellID and item.kind == kind then
            return id
        end
    end
end

Guard("CDVViewers", function(tag)
    local parts = {}
    for _, viewer in ipairs({ EssentialCooldownViewer, UtilityCooldownViewer, BuffIconCooldownViewer, BuffBarCooldownViewer }) do
        local names = {}
        for _, frame in ipairs(Frames(viewer)) do
            local name = M.ItemSource(frame.item)
            local sweep = frame.sweepDuration and (" %.0fs"):format(frame.sweepStart + frame.sweepDuration - GetTime()) or ""
            names[#names + 1] = tostring(name) .. sweep
        end
        parts[#parts + 1] = ("%s %s %dx%d [%s]"):format(viewer:GetName(), viewer:IsShown() and "shown" or "hidden",
            viewer:GetWidth(), viewer:GetHeight(), table.concat(names, ", "))
    end
    Log(tag .. ": " .. table.concat(parts, "; "))
end)

Guard("CDVShown", function(what, want)
    local shown = 0
    for _, viewer in ipairs({ EssentialCooldownViewer, UtilityCooldownViewer, BuffIconCooldownViewer, BuffBarCooldownViewer }) do
        shown = shown + (viewer:IsShown() and 1 or 0)
    end
    CDVCheck(what, shown, want)
end)

-- Bloodrage as a tracked buff icon, Rend and Berserker Rage as tracked bars, and alerts on Bloodrage
Guard("CDVLayout", function()
    local Status = Enum.CooldownLayoutStatus
    CDVCheck("Bloodrage buff to Tracked Buffs", M.Data:SetCategory(Row(BLOODRAGE, "passive"), Category.TrackedBuff), Status.Success)
    CDVCheck("Rend to Tracked Bars", M.Data:SetCategory(Row(REND, "passive"), Category.TrackedBar), Status.Success)
    CDVCheck("Berserker Rage buff to Tracked Bars", M.Data:SetCategory(Row(BERSERKER_RAGE, "passive"), Category.TrackedBar), Status.Success)
    CDVCheck("a layout was made", M.Layouts:GetActiveName(), "Warrior")
    CDVCheck("it can be renamed", M.Layouts:Rename(M.Layouts:GetActiveID(), "QA"), Status.Success)
    local bloodrage = Row(BLOODRAGE, "active")
    local a = M.Alerts:Add(bloodrage, Enum.CooldownViewerAlertType.Visual, Enum.CooldownViewerAlertEventType.OnCooldown, "MarchingAnts")
    local b = M.Alerts:Add(bloodrage, Enum.CooldownViewerAlertType.Sound, Enum.CooldownViewerAlertEventType.OnCooldown, "ding1")
    CDVCheck("alerts added", a + b, 0)
    CDVCheck("Bloodrage on the Utility viewer", Find(UtilityCooldownViewer, BLOODRAGE) and 1 or 0, 1)
    CDVCheck("Rend on the Essential viewer", Find(EssentialCooldownViewer, REND) and 1 or 0, 1)
    CDVCheck("no buff icon while Bloodrage is down", #Frames(BuffIconCooldownViewer), 0)
end)

-- the countdown numbers and the sweep colour come from the Cooldown frame (forever/button-visuals)
Guard("CDVState", function(tag)
    Log(("%s: target %s, combat %s, rage %s, sounds %d"):format(tag, tostring(UnitName("target")),
        tostring(UnitAffectingCombat("player")), tostring(UnitMana("player")), sounds))
end)

Guard("CDVAfterBloodrage", function()
    local frame = Find(UtilityCooldownViewer, BLOODRAGE)
    CDVCheck("Bloodrage sweeps on Utility", frame and frame.cooldown:IsShown() and 1 or 0, 1)
    CDVCheck("showing its own buff first", frame and frame.sweepDuration and frame.sweepDuration <= 15 and 1 or 0, 1)
    CDVCheck("its alert visual plays", frame and frame.alertEffect and frame.alertEffect:IsShown() and 1 or 0, 1)
    CDVCheck("its alert sound played", sounds >= 1 and 1 or 0, 1)
    local buff = Find(BuffIconCooldownViewer, BLOODRAGE)
    CDVCheck("the Bloodrage buff icon is up", buff and 1 or 0, 1)
    CDVCheck("with the buff's time", buff and buff.sweepDuration and buff.sweepDuration <= 15 and 1 or 0, 1)
end)

-- a cast can miss: again while the dummy does not have it
Guard("CDVCastRend", function()
    if not Find(BuffBarCooldownViewer, REND) then
        MadosQASecure([[CastSpellByName("Rend")]])
    end
end)

Guard("CDVAfterRend", function()
    local bar = Find(BuffBarCooldownViewer, REND)
    CDVCheck("the Rend bar is up", bar and 1 or 0, 1)
    CDVCheck("and filled", bar and bar.fill:IsShown() and 1 or 0, 1)
    local icon = Find(EssentialCooldownViewer, REND)
    CDVCheck("Rend's time shows on its Essential icon", icon and icon.sweepDuration and icon.sweepDuration > 1.5 and 1 or 0, 1)
end)

Guard("CDVAfterThunderClap", function()
    local frame = Find(EssentialCooldownViewer, THUNDER_CLAP)
    Log(("Thunder Clap: frame %s, sweep %s, desaturated %s"):format(tostring(frame ~= nil),
        tostring(frame and frame.sweepDuration), tostring(frame and frame.icon:IsDesaturated())))
    CDVCheck("Thunder Clap sweeps on Essential", frame and frame.sweepDuration and frame.sweepDuration > 1.5 and 1 or 0, 1)
    CDVCheck("greyed while it cools down", frame and frame.icon:IsDesaturated() and 1 or 0, 1)
end)

Guard("CDVAfterBerserkerRage", function()
    local bar = Find(BuffBarCooldownViewer, BERSERKER_RAGE)
    CDVCheck("the Berserker Rage bar is up", bar and 1 or 0, 1)
    CDVCheck("and filled as well", bar and bar.fill:IsShown() and 1 or 0, 1)
end)

Guard("CDVAfterFight", function()
    CDVCheck("the Bloodrage buff icon went with the buff", Find(BuffIconCooldownViewer, BLOODRAGE) and 1 or 0, 0)
    local frame = Find(UtilityCooldownViewer, BLOODRAGE)
    CDVCheck("its long cooldown shows now", frame and frame.sweepDuration and frame.sweepDuration >= 50 and 1 or 0, 1)
    CDVCheck("and the icon is grey", frame and frame.icon:IsDesaturated() and 1 or 0, 1)
end)

Guard("CDVWindow", function(tab)
    if tab then
        local button = _G["CooldownViewerSettingsTab" .. tab]
        button:GetScript("OnClick")(button)
    else
        CooldownViewerSettings_Show()
    end
    CDVCheck("settings window shown", CooldownViewerSettings:IsShown() and 1 or 0, 1)
    Log(("window %dx%d, layout drop-down reads %s"):format(CooldownViewerSettings:GetWidth(), CooldownViewerSettings:GetHeight(),
        tostring(CooldownViewerSettingsLayoutDropDownText and CooldownViewerSettingsLayoutDropDownText:GetText())))
end)

Guard("CDVAlertEditor", function()
    CooldownViewerAlertDialog:Open(Row(BLOODRAGE, "active"), 1)
    CDVCheck("alert editor shown", CooldownViewerAlertDialog:IsShown() and 1 or 0, 1)
end)

Guard("CDVLayoutMenu", function()
    ToggleDropDownMenu(1, nil, CooldownViewerSettingsLayoutDropDown)
    CDVCheck("layout menu open", DropDownList1:IsShown() and 1 or 0, 1)
end)

Guard("CDVCloseWindow", function()
    CloseDropDownMenus()
    CooldownViewerSettings:Hide()
    CDVCheck("the layout was saved on close", type(CENTURION_COOLDOWN_VIEWER) == "table"
        and string.find(CENTURION_COOLDOWN_VIEWER.layoutData or "", "|QA", 1, true) and 1 or 0, 1)
end)

local function Overlay(key)
    for _, child in ipairs({ CenturionEditModeOverlays:GetChildren() }) do
        if child.sys and child.sys.key == key then
            return child
        end
    end
end

-- click a viewer's box: its settings page opens
Guard("CDVSelect", function(key)
    local box = Overlay(key)
    CDVCheck(key .. " has a box", box and box:IsShown() and 1 or 0, 1)
    box:GetScript("OnMouseDown")(box, "LeftButton")
    box:GetScript("OnMouseUp")(box, "LeftButton")
    local labels = {}
    for _, child in ipairs({ CenturionEditModeSettings:GetChildren() }) do
        if child.controls and child:IsShown() then
            for _, control in ipairs(child.controls) do
                labels[#labels + 1] = control.def.label
            end
        end
    end
    Log(key .. " settings: " .. table.concat(labels, " / "))
end)

-- move a slider of the open settings page
Guard("CDVSlider", function(label, value)
    for _, child in ipairs({ CenturionEditModeSettings:GetChildren() }) do
        if child.controls and child:IsShown() then
            for _, control in ipairs(child.controls) do
                if control.def.label == label then
                    control:SetValue(value)
                    Log(("slider %s = %s"):format(label, tostring(value)))
                    return
                end
            end
        end
    end
    Log("CHECK FAIL slider " .. label .. " not found")
end)

Guard("CDVLeaveEditMode", function()
    SlashCmdList.CENTURIONEDITMODE()
    -- drop the changes made for the screenshots
    local dialog = StaticPopupDialogs.CENTURION_EDITMODE_UNSAVED
    StaticPopup_Hide("CENTURION_EDITMODE_UNSAVED")
    dialog.OnCancel(nil, { close = true })
    CDVCheck("essential back at full size", math.floor(EssentialCooldownViewer:GetScale() * 100 + 0.5), 100)
end)

-- after the reload
Guard("CDVReloaded", function()
    CDVCheck("reload: the manager is still on", GetCVar("cooldownViewerEnabled"), "1")
    CDVShown("reload: viewers shown at login", 4)
    CDVCheck("reload: the saved layout is active", M.Layouts:GetActiveName(), "QA")
    CDVCheck("reload: Bloodrage is a tracked buff", M.Data:GetItem(Row(BLOODRAGE, "passive")).category, Category.TrackedBuff)
    CDVCheck("reload: Rend is a tracked bar", M.Data:GetItem(Row(REND, "passive")).category, Category.TrackedBar)
    CDVCheck("reload: Berserker Rage is a tracked bar", M.Data:GetItem(Row(BERSERKER_RAGE, "passive")).category, Category.TrackedBar)
    CDVCheck("reload: Bloodrage kept its two alerts", #M.Alerts:Get(Row(BLOODRAGE, "active")), 2)
    CDVWindow()
    CDVWindow(2)
end)

Guard("CDVCleanup", function()
    CooldownViewerSettings:Hide()
    M.Layouts:Load("")
    M.Layouts.dirty = true
    M.Layouts:Save()
    CDVCheck("back on the starter layout", M.Layouts:GetActiveName(), "Starter Layout")
end)

local AFTER_RELOAD = {
    {"wait", 5},
    {"run", "CDVReloaded()"}, {"wait", 1},
    {"shot", "after a UI reload: the saved layout on the Buffs tab"},
    {"run", "CDVCleanup()"},
    {"run", "MadosQASecure([[CastSpellByName(\"Battle Stance\")]])"},
    {"cvar", "cooldownViewerEnabled", "0"},
    {"cvar", "countdownForCooldowns", "0"},
    {"wait", 1},
    {"quit"},
}

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "CDVStart()"},
    {"cvar", "cooldownViewerEnabled", "0"}, {"wait", 1},
    {"run", "CDVShown('viewers shown while off', 0)"},
    {"cvar", "cooldownViewerEnabled", "1"}, {"wait", 1},
    {"run", "CDVShown('viewers shown while on', 4)"},
    {"run", "CDVViewers('starter layout')"},
    {"shot", "manager on, starter layout"},
    {"cvar", "countdownForCooldowns", "1"}, -- button-visuals' numbers; the viewers' Show Timer needs it on
    {"run", "CDVLayout()"}, {"wait", 0.5},
    {"run", "CDVViewers('QA layout')"},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 1},
    {"run", "CDVCheck('target', UnitName('target'), \"" .. DUMMY .. "\")"},
    {"run", "MadosQASecure('AttackTarget()')"}, {"wait", 0.5},
    {"run", "MadosQASecure([[CastSpellByName(\"Bloodrage\")]])"}, {"wait", 0.8},
    {"run", "CDVState('after Bloodrage') CDVViewers('after Bloodrage') CDVAfterBloodrage()"},
    {"shot", "Bloodrage: cooldown on Utility, buff icon, alert visual"},
    {"run", "CDVCastRend()"}, {"wait", 1.7}, {"run", "CDVCastRend()"}, {"wait", 1.7},
    {"run", "CDVCastRend()"}, {"wait", 1.7},
    {"run", "CDVState('after Rend') CDVViewers('after Rend') CDVAfterRend()"},
    {"shot", "Rend: bar and Essential icon"},
    {"run", "MadosQASecure([[CastSpellByName(\"Thunder Clap\")]])"}, {"wait", 0.7},
    {"run", "CDVState('after Thunder Clap') CDVViewers('after Thunder Clap') CDVAfterThunderClap()"},
    {"shot", "Thunder Clap: cooldown on Essential"},
    {"run", "MadosQASecure([[CastSpellByName(\"Berserker Stance\")]])"}, {"wait", 1.7},
    {"run", "MadosQASecure([[CastSpellByName(\"Berserker Rage\")]])"}, {"wait", 1},
    {"run", "CDVState('after Berserker Rage') CDVViewers('after Berserker Rage') CDVAfterBerserkerRage()"},
    {"shot", "later in the fight"},
    -- the settings window and Edit Mode, out of combat
    {"run", "MadosQASecure('StopAttack() ClearTarget()')"}, {"wait", 9},
    {"run", "CDVCheck('out of combat', UnitAffectingCombat('player') and 1 or 0, 0)"},
    {"run", "CDVViewers('after the fight') CDVAfterFight()"},
    {"run", "CDVWindow()"}, {"wait", 1},
    {"shot", "Cooldown Settings: Spells"},
    {"run", "CDVWindow(2)"}, {"wait", 1},
    {"shot", "Cooldown Settings: Buffs"},
    {"run", "CDVWindow(3)"}, {"wait", 1},
    {"shot", "Cooldown Settings: Group Buffs"},
    {"run", "CDVWindow(1) CDVAlertEditor()"}, {"wait", 1},
    {"shot", "Cooldown Settings: alert editor"},
    {"run", "CooldownViewerAlertDialog:Hide() CDVLayoutMenu()"}, {"wait", 1},
    {"shot", "Cooldown Settings: layout menu"},
    {"run", "CDVCloseWindow()"}, {"wait", 1},
    {"run", "CenturionEditMode_Open()"}, {"wait", 2},
    {"run", "CDVViewers('edit mode') CDVSelect('CooldownViewerEssential')"}, {"wait", 1},
    {"shot", "Edit Mode: the four viewers, Essential selected"},
    {"run", "CDVSlider('Icon Size', 150) CDVSlider('Icon Padding', 10)"}, {"wait", 1},
    {"run", "CDVViewers('edit mode, bigger')"},
    {"shot", "Edit Mode: Essential at 150% with padding 10"},
    {"run", "CDVSelect('CooldownViewerBuffBar')"}, {"wait", 1},
    {"shot", "Edit Mode: Tracked Bars selected"},
    {"run", "CDVLeaveEditMode()"}, {"wait", 1},
    {"run", "CenturionCooldownViewer_OpenOptions()"}, {"wait", 2},
    {"run", "CDVCheck('options page shown', CenturionCooldownViewerOptionsPanel:IsVisible() and 1 or 0, 1)"},
    {"run", "CDVCheck('enable box ticked', CenturionCooldownViewerEnableCheck:GetChecked() and 1 or 0, 1)"},
    {"shot", "Interface > Centurion > Cooldown Manager"},
    {"run", "InterfaceOptionsFrame:Hide()"},
    {"wait", 1},
    {"run", "MadosSelfTestLog.cdvReload = GetTime() MadosQASecure('ReloadUI()')"},
    -- only reached when the reload did not happen
    {"wait", 15},
    {"run", "CDVCheck('the UI reloaded', 0, 1)"},
    {"quit"},
}

-- the harness starts its steps again after the reload: give it the second half. The mark is in the
-- harness's own saved log, which is there from ADDON_LOADED on.
local resume = CreateFrame("Frame")
resume:RegisterEvent("ADDON_LOADED")
resume:SetScript("OnEvent", function(self, event, name)
    if name ~= "MadosSelfTest" then return end
    local marked = MadosSelfTestLog.cdvReload
    MadosSelfTestLog.cdvReload = nil
    -- a mark left by an earlier run (its reload never came) is old
    if marked and GetTime() >= marked and GetTime() - marked < 60 then
        for i = #MadosSelfTestScenario, 1, -1 do
            MadosSelfTestScenario[i] = nil
        end
        for i, step in ipairs(AFTER_RELOAD) do
            MadosSelfTestScenario[i] = step
        end
    end
end)
