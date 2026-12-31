-- Favorite mounts and the Summon Random Favorite Mount button, in both Pets & Mounts windows.
--   -Map 1 -Place '-603,-4250,39,0' -Sql scenarios\mount_favorites_setup.sql   (Valley of Trials, open air)
-- then mount_favorites_relog.lua with -KeepConfig (the favorite is still there after a new login),
-- then mount_favorites_cleanup.sql through ~/wq.sh.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local BROWN_HORSE, WHITE_STEED, WIND_RIDER = 458, 23228, 32243

local function Log(text) table.insert(MadosSelfTestLog, "MOUNT " .. text) end

function MountCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local listener = CreateFrame("Frame")
listener:RegisterEvent("UI_ERROR_MESSAGE")
listener:SetScript("OnEvent", function(_, _, message) Log("error text: " .. tostring(message)) end)

local function At(spell)
    for i = 1, GetNumCompanions("MOUNT") do
        local _, _, id, _, active = GetCompanionInfo("MOUNT", i)
        if id == spell then return i, active end
    end
end

function MountList(tag)
    local parts = {}
    for i = 1, GetNumCompanions("MOUNT") do
        local _, name, spell, _, active = GetCompanionInfo("MOUNT", i)
        local usable, flying = GetCompanionUsable("MOUNT", i)
        parts[i] = ("%d %s (%d)%s%s%s"):format(i, tostring(name), spell, active and " active" or "",
            usable and " usable" or "", flying and " flying" or "")
    end
    Log(tag .. ": " .. table.concat(parts, "; "))
end

function MountSorted(first)
    local last
    for i = first, GetNumCompanions("MOUNT") do
        local _, name = GetCompanionInfo("MOUNT", i)
        if last and name:lower() < last then return "no" end
        last = name:lower()
    end
    return "yes"
end

function MountActive() for i = 1, GetNumCompanions("MOUNT") do
    local _, _, spell, _, active = GetCompanionInfo("MOUNT", i)
    if active then return spell end
end end

function MountPlace(spell) return (At(spell)) end
function MountUsable(spell) local usable = GetCompanionUsable("MOUNT", At(spell)); return usable and 1 or 0 end
function MountFlies(spell) local _, flying = GetCompanionUsable("MOUNT", At(spell)); return flying and 1 or 0 end

-- Clicks the shown random button of whichever window is open
local function RandomButton()
    local frame = EnumerateFrames()
    while frame do
        if frame.title == "Summon Random Favorite Mount" and frame:IsVisible() then return frame end
        frame = EnumerateFrames(frame)
    end
end
function MountButton(script)
    local button = RandomButton()
    if not button then Log("CHECK FAIL no random button on screen"); return end
    button:GetScript(script)(button)
end

function MountMenu(entry)
    local button = _G["DropDownList1Button" .. entry]
    return DropDownList1:IsShown() and button:GetText() or nil
end

function MountRow(spell)
    local frame = EnumerateFrames()
    while frame do
        if frame.star and frame.entry and frame.entry.key == spell and frame:IsVisible() then return frame end
        frame = EnumerateFrames(frame)
    end
end

function MountClean()
    PickupAction(60); ClearCursor()
    for i = GetNumMacros(), 1, -1 do
        local _, _, body = GetMacroInfo(i)
        if body == "/randommount" then DeleteMacro(i) end
    end
end

MadosSelfTestScenario = {
    {"wait", 14},
    {"run", "MountList('login')"},
    {"run", "MountCheck('mounts', GetNumCompanions('MOUNT'), 5)"},
    {"run", "MountCheck('sorted by name', MountSorted(1), 'yes')"},
    {"run", "MountCheck('ground mount usable', MountUsable(458), 1)"},
    {"run", "MountCheck('ground mount does not fly', MountFlies(458), 0)"},
    {"run", "MountCheck('wind rider flies', MountFlies(32243), 1)"},
    {"run", "MountCheck('binding name', BINDING_NAME_CENTURIONMOUNT_RANDOM, 'Summon Random Favorite Mount')"},

    -- the stock window
    {"run", "CENTURION_FOREVER_PANE_ENABLED = false; ToggleCharacter('PetPaperDollFrame'); PetPaperDollFrame_SetTab(3)"}, {"wait", 2},
    {"run", "CompanionButton_OnClick(_G['CompanionButton' .. MountPlace(23228)], 'RightButton')"}, {"wait", 1},
    {"run", "MountCheck('menu 1', MountMenu(1), 'Mount')"},
    {"run", "MountCheck('menu 2', MountMenu(2), 'Set Favorite')"},
    {"shot", "stock window, menu"},
    {"run", "DropDownList1Button2:Click()"}, {"wait", 1},
    {"run", "MountCheck('White Steed first', MountPlace(23228), 1)"},
    {"run", "MountCheck('the rest by name', MountSorted(2), 'yes')"},
    {"shot", "stock window, one star, first"},
    {"run", "MountButton('OnClick')"}, {"wait", 5},
    {"run", "MountCheck('random picks the only favorite', MountActive(), 23228)"},
    {"run", "MountButton('OnClick')"}, {"wait", 2},
    {"run", "MountCheck('pressed again: dismounted', MountActive(), nil)"},
    {"run", "HideUIPanel(CharacterFrame)"}, {"wait", 1},

    -- the Forever window
    {"run", "CENTURION_FOREVER_PANE_ENABLED = true; ToggleCharacter('PaperDollFrame')"}, {"wait", 2},
    {"run", "for _, f in pairs({CenturionForeverCharacterPane:GetChildren()}) do for _, b in pairs({f:GetChildren()}) do if b.selected and b:GetScript('OnClick') then MountLastTab = b end end end MountLastTab:Click()"}, {"wait", 2},
    {"run", "MountRow(458):GetScript('OnClick')(MountRow(458), 'RightButton')"}, {"wait", 1},
    {"run", "MountCheck('Forever menu 2', MountMenu(2), 'Set Favorite')"},
    {"shot", "Forever window, menu"},
    {"run", "DropDownList1Button2:Click()"}, {"wait", 1},
    {"run", "MountCheck('two favorites first', MountPlace(458) + MountPlace(23228), 3)"},
    {"run", "MountRow(23228):GetScript('OnClick')(MountRow(23228), 'LeftButton')"}, {"wait", 2},
    {"shot", "Forever window, two stars"},
    {"run", "CenturionMounts.SetFavorite(458, false)"}, {"wait", 1},
    {"run", "MountCheck('one favorite again', MountPlace(23228), 1)"},

    -- on the action bar, as a macro
    {"run", "MountButton('OnDragStart')"},
    {"run", "MountCheck('cursor', (GetCursorInfo()), 'macro')"},
    {"run", "PlaceAction(60); ClearCursor()"}, {"wait", 1},
    {"run", "MountCheck('on the bar', (GetActionInfo(60)), 'macro')"},
    {"run", "MountCheck('its icon', GetActionTexture(60), 'Interface\\\\Icons\\\\Ability_Mount_RidingHorse')"},
    {"run", "HideUIPanel(CharacterFrame)"},
    {"run", "MadosQASecure('UseAction(60)')"}, {"wait", 5},
    {"run", "MountCheck('the bar button mounts', MountActive(), 23228)"},
    {"shot", "mounted from the bar"},
    {"run", "MadosQASecure('UseAction(60)')"}, {"wait", 2},
    {"run", "MountCheck('and dismounts', MountActive(), nil)"},
    {"run", "MountClean()"},
    {"run", "MountList('end')"},
    {"wait", 2}, {"quit"},
}
