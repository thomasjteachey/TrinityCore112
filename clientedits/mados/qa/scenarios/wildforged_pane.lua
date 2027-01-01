-- The character window's Wildforged bonuses, stock window and Forever window, on the private test realm (tools/tanaris/realm/rts-qa.ps1):
-- the client's sum against the realm's (.rolled totals), rows that fit, tooltips, a piece off and on. "shot N" lines name the pictures.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f PANE %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local shots = 0
local function Shot(label) shots = shots + 1 Log(("shot %d %s"):format(shots, label)) Screenshot() wait(0.5) end

local heard = {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM")
ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:SetScript("OnEvent", function(_, _, text) table.insert(heard, text) end)
local function GM(text, seconds) heard = {} SendChatMessage(text, "SAY") wait(seconds or 0.5) end

local function Rolled(id) return id and id >= 300000 and id < 305200 end
-- orange: two-handed axe, trinket, helm, neck, mantle, cloak, chest, belt, legs, boots, cuffs, gloves, ring
local WEAR = { 304384, 303584, 300084, 303384, 300184, 303284, 300284, 300584, 300684, 300784, 300384, 300484, 303484 }
local function Clean()
    for slot = 1, 18 do
        if Rolled(GetInventoryItemID("player", slot)) then Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(slot)) wait(0.3) end
    end
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if Rolled(GetContainerItemID(bag, slot)) then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.2) end
        end
    end
    wait(0.6)
end

-- the words of a realm's line, by the client's name for the stat
local WORDS = {
    ["Strength"] = "strength", ["Agility"] = "agility", ["Stamina"] = "stamina", ["Intellect"] = "intellect", ["Spirit"] = "spirit",
    ["Fire Spell Damage"] = "fire", ["Holy Spell Damage"] = "holy", ["Frost Spell Damage"] = "frost", ["Shadow Spell Damage"] = "shadow",
    ["Nature Spell Damage"] = "nature", ["Spell Damage and Healing"] = "spellPower", ["Healing"] = "healing",
    ["run speed"] = "runSpeed", ["mounted speed"] = "mountSpeed", ["melee critical strike chance"] = "meleeCrit",
    ["ranged critical strike chance"] = "rangedCrit", ["spell critical strike chance"] = "spellCrit", ["critical strike chance"] = "allCrit",
    ["melee attack speed"] = "meleeHaste", ["ranged attack speed"] = "rangedHaste", ["casting speed"] = "castHaste",
    ["attack and casting speed"] = "allHaste", ["melee damage"] = "meleeDamage", ["ranged damage"] = "rangedDamage",
    ["spell damage"] = "spellDamage", ["damage"] = "allDamage", ["less physical damage taken"] = "physicalTaken",
    ["less spell damage taken"] = "spellTaken", ["less damage taken"] = "allTaken", ["chance to resist spells"] = "resist",
    ["chance to dodge"] = "dodge", ["chance to block"] = "block", ["chance to parry"] = "parry", ["gold from loot"] = "gold",
}
local function FromLine(text)
    text = text:gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", ""):gsub("^%s+", "")
    local number = tonumber(text:match("(%d+%.?%d*)"))
    if not number then return end
    if text:find("^Debuffs on you") then return "debuffTaken", number end
    if text:find("^Your debuffs") then return "debuffDone", number end
    if text:find("^Disarms on you") then return "disarm", number end
    if text:find("^Items you loot") then return "luck", number end
    return WORDS[text:gsub("^%+?%d+%.?%d*%%?%s*", "")], number
end
local function Compare(label)
    GM(".rolled totals", 0.8)
    local realm, mine, fine, count = {}, GetWildforgedBonuses(), true, 0
    for i = 1, #heard do
        local name, value = FromLine(heard[i])
        if name then realm[name] = value count = count + 1 else Log("    not a bonus: " .. heard[i]) end
    end
    for name, value in pairs(realm) do if math.abs((mine[name] or 0) - value) > 0.06 then fine = false Log(("    %s: realm %.1f, window %.1f"):format(name, value, mine[name] or 0)) end end
    for name, value in pairs(mine) do if not realm[name] then fine = false Log(("    %s: only the window has it, %.1f"):format(name, value)) end end
    Check(fine, ("%s: the window adds up what the realm does, %d bonuses"):format(label, count))
    return count
end

local function Pick(side, category)     -- as a click in the dropdown does
    Secure(('SetCVar("playerStat%sDropdown", "%s") UIDropDownMenu_SetSelectedValue(PlayerStatFrame%sDropDown, "%s") UpdatePaperdollStats("PlayerStatFrame%s", "%s")')
        :format(side, category, side, category, side, category))
end
local function Rows(prefix, count, width)
    local out = {}
    for i = 1, count do
        local label, value, row = _G[prefix .. i .. "Label"], _G[prefix .. i .. "StatText"], _G[prefix .. i]
        if row:IsVisible() and (label:GetText() or "") ~= "" then
            table.insert(out, label:GetText() .. " " .. (value:GetText() or ""))
            local taken = label:GetStringWidth() + value:GetStringWidth()
            Log(("    %s %s (%d of %d wide) / %s"):format(label:GetText(), value:GetText() or "", taken, width, tostring(row.tooltip2):gsub("\n", " ; ")))
            Check(taken <= width - 4, "row " .. i .. " fits, with a gap")
        end
    end
    return out
end
local function Open(forever)
    if CharacterFrame:IsShown() then HideUIPanel(CharacterFrame) wait(0.4) end
    CENTURION_FOREVER_PANE_ENABLED = forever
    ToggleCharacter("PaperDollFrame")
    wait(1)
    Check(PaperDollFrame:IsVisible() and (CenturionForeverCharacterPane ~= nil and CenturionForeverCharacterPane:IsVisible() and true or false) == forever, "opened the " .. (forever and "Forever" or "stock") .. " window")
end
local function ForeverRows() return Rows("CenturionForeverWildforged", 9, 193 - 19) end

local function Run()
    local left, right, pane = GetCVar("playerStatLeftDropdown"), GetCVar("playerStatRightDropdown"), CENTURION_FOREVER_PANE_ENABLED
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end
    Check(not UnitIsDeadOrGhost("player"), "alive")
    GM(".gm on")
    GM(".levelup " .. (60 - UnitLevel("player")), 1)
    Clean()
    Check(next(GetWildforgedBonuses()) == nil, "no bonuses without the gear")
    Open(false)
    Pick("Left", "PLAYERSTAT_WILDFORGED")
    local function Offered() for _, option in ipairs(PLAYERSTAT_DROPDOWN_OPTIONS) do if option == "PLAYERSTAT_WILDFORGED" then return true end end return false end
    local function Bare(label)
        Check(not Offered(), label .. ": the dropdown does not offer it")
        Check(PlayerStatFrameLeftDropDownText:GetText() == "Base Stats" and (PlayerStatFrameLeft1Label:GetText() or ""):find("Strength") ~= nil,
            label .. ": base stats in its place, named " .. tostring(PlayerStatFrameLeftDropDownText:GetText()))
    end
    Bare("no gear")
    HideUIPanel(CharacterFrame) wait(0.4) Open(false)
    Bare("no gear, opened again")
    Shot("stock window without the gear, Wildforged chosen before")
    Open(true)
    Check(#ForeverRows() == 0, "the Forever window has no such section then")
    HideUIPanel(CharacterFrame)

    for _, entry in ipairs(WEAR) do       -- one at a time: what comes off fills the bags
        GM(".additem " .. entry, 0.5)
        Check(GetItemCount(entry) > 0, "got " .. entry .. " " .. table.concat(heard, "; "))
        Secure(("EquipItemByName(%d)"):format(entry)) wait(0.35)
        if StaticPopup1:IsShown() then StaticPopup1Button1:Click() wait(0.3) end
        Check(IsEquippedItem(entry), "wears " .. entry .. " " .. table.concat(heard, "; "))
    end
    wait(0.8)
    Check(Compare("dressed") > 8, "enough bonuses to look at")

    Open(false)
    Pick("Left", "PLAYERSTAT_WILDFORGED") Pick("Right", "PLAYERSTAT_MELEE_COMBAT")
    local before = Rows("PlayerStatFrameLeft", 6, 104)
    wait(1.2)       -- longer than the Speed row's own refresh
    local again = Rows("PlayerStatFrameLeft", 6, 104)
    Check(table.concat(before, "|") == table.concat(again, "|") and #before >= 4, "the stock rows stay what they are")
    PaperDollStatTooltip(PlayerStatFrameLeft1)
    Shot("stock window, Wildforged and Melee")
    PaperDollStatTooltip(PlayerStatFrameLeft6)
    Shot("stock window, the last row's tooltip")
    GameTooltip:Hide()
    ToggleDropDownMenu(nil, nil, PlayerStatFrameLeftDropDown)
    wait(0.4)
    local found
    for i = 1, UIDROPDOWNMENU_MAXBUTTONS do
        local button = _G["DropDownList1Button" .. i]
        if button and button:IsShown() and button:GetText() == "Wildforged" then found = i end
    end
    Check(found ~= nil, "the dropdown offers Wildforged")
    Shot("the dropdown")
    CloseDropDownMenus()
    for _, category in ipairs({ "BASE_STATS", "MELEE_COMBAT", "RANGED_COMBAT", "SPELL_COMBAT", "DEFENSES" }) do
        Pick("Left", "PLAYERSTAT_" .. category)
        for _ = 1, 3 do PaperDollFrame_UpdateStats() end
        Log(category)
        local bonus, notes = GetWildforgedBonuses(), 0
        for i = 1, 6 do
            local row = _G["PlayerStatFrameLeft" .. i]
            local many = row.tooltip and select(2, (row.tooltip2 or ""):gsub("Wildforged gear", "")) or 0
            if many > 0 then notes = notes + 1 Log("    " .. i .. ": " .. row.tooltip2:gsub("\n", " ; ")) end
            Check(many <= 1, "row " .. i .. " names the gear once at most")
        end
        if category == "BASE_STATS" then
            local want = 0
            for _, name in ipairs({ "strength", "agility", "stamina", "intellect", "spirit", "runSpeed" }) do if bonus[name] then want = want + 1 end end
            Check(notes == want, ("%d of the base stats name the gear"):format(want))
            Check((PlayerStatFrameLeft6Label:GetText() or ""):find("Speed") ~= nil, "the last row is Speed again")
        end
    end

    -- the widest numbers gear can give, whatever this run rolled
    local Real = GetWildforgedBonuses
    local wide = {
        { allDamage = 28.8, meleeDamage = 99.9, allHaste = 28.8, castHaste = 99.9, allTaken = 28.8, spellTaken = 60, resist = 38.8, debuffTaken = 88.8, debuffDone = 88.8, gold = 150 },
        { allDamage = 9.8, allHaste = 9.8, allTaken = 9.8, resist = 9.8, debuffTaken = 9.8, debuffDone = 9.8 },
        { allDamage = 88.8, disarm = 50, gold = 150, luck = 3 },
    }
    local function Wide(label, prefix, count, width)
        for i, set in ipairs(wide) do
            GetWildforgedBonuses = function() return set end
            PaperDollFrame_UpdateStats()
            wait(0.5)
            Log(label .. ", wide set " .. i)
            Check(#Rows(prefix, count, width) >= 4, "its rows are there")
        end
        GetWildforgedBonuses = Real
        PaperDollFrame_UpdateStats()
        wait(0.5)
    end
    Pick("Left", "PLAYERSTAT_WILDFORGED")
    Wide("stock", "PlayerStatFrameLeft", 6, 104)

    Open(true)
    wait(0.6)
    Wide("Forever", "CenturionForeverWildforged", 9, 193 - 19)
    local rows = ForeverRows()
    Check(#rows == #BCS.Wildforged.Rows() and #rows >= 4, #rows .. " rows in the Forever window")
    local scroll
    for _, child in ipairs({ CenturionForeverStatsScroll:GetParent():GetChildren() }) do
        if child:GetObjectType() == "Slider" then scroll = child end
    end
    Shot("Forever window, top")
    scroll:SetValue(select(2, scroll:GetMinMaxValues()))
    wait(0.3)
    PaperDollStatTooltip(CenturionForeverWildforged1)
    Shot("Forever window, Wildforged")
    GameTooltip:Hide()

    -- open window, a piece off: the rows follow
    local worn = table.concat(rows, "|")
    for _, slot in ipairs({ 16, 5, 11, 13 }) do Secure(("PickupInventoryItem(%d) PutItemInBackpack()"):format(slot)) wait(0.5) end
    wait(0.8)
    Compare("four pieces off")
    rows = ForeverRows()
    Check(table.concat(rows, "|") ~= worn and #rows == #BCS.Wildforged.Rows(), "the open Forever window followed")

    -- everything off while the stock window is open and shows the category
    Open(false)
    Pick("Left", "PLAYERSTAT_WILDFORGED")
    Check(Offered() and PlayerStatFrameLeftDropDownText:GetText() == "Wildforged", "offered and named while worn")
    Clean()
    Bare("all taken off")
    HideUIPanel(CharacterFrame)
    CENTURION_FOREVER_PANE_ENABLED = pane
    SetCVar("playerStatLeftDropdown", left) SetCVar("playerStatRightDropdown", right)
    GM(".gm off")
    Log("done")
end

local script = coroutine.create(function()
    wait(4)
    Run()
    wait(0.5)
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
