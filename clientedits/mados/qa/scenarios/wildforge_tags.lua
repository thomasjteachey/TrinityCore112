-- "Wildforged" above monsters' names, the white primary stats and the auction house's check button, on the private test realm: what
-- wildforge_orbs.lua needs. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'. The names themselves are for the pictures.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f TAGS %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end        -- the login screen's, in every test of this realm
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.5) end
local heard, said, errors = {}, {}, {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("CHAT_MSG_SAY") ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:SetScript("OnEvent", function(_, event, text)
    table.insert(event == "CHAT_MSG_SAY" and said or event == "CHAT_MSG_SYSTEM" and heard or errors, text)
    Log(event .. " " .. tostring(text):gsub("|", "!"))
end)
local function GM(text, seconds) heard = {} SendChatMessage(text, "SAY") wait(seconds or 0.6) end

local function Find(entry, skip)
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if GetContainerItemID(bag, slot) == entry and not (skip and skip[bag * 100 + slot]) then return bag, slot end
        end
    end
end
local function Lines(set)
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER")
    set(GameTooltip)
    local out = {}
    for i = 1, GameTooltip:NumLines() do table.insert(out, _G["GameTooltipTextLeft" .. i]:GetText() or "") end
    return out
end
local function Sum(lines)
    local sum = {}
    for _, text in ipairs(lines) do
        local number = text:match("^%+?(%d+%.?%d*)")
        if number and (text:find("^%+") or text:find("less .* taken$")) then
            local key = text:gsub("%d+%.?%d*", "#", 1)
            sum[key] = (sum[key] or 0) + tonumber(number)
        end
    end
    return sum
end
local function Same(a, b)
    for key, value in pairs(a) do if math.abs((b[key] or 0) - value) > 0.051 then Log(("    %s: %.1f and %.1f"):format(key, value, b[key] or 0)) return false end end
    for key in pairs(b) do if not a[key] then Log("    " .. key .. ": only one side has it") return false end end
    return true
end
local function Seed(link) return tonumber(link:match("item:%d+:%-?%d+:%-?%d+:%-?%d+:%-?%d+:%-?%d+:(%-?%d+)")) end
local function Clean()
    local function Ours(id) return id and id >= 300000 and id < 306000 end
    for slot = 1, 18 do
        if Ours(GetInventoryItemID("player", slot)) then Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(slot)) wait(0.4) end
    end
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if Ours(GetContainerItemID(bag, slot)) then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.25) end
        end
    end
    wait(1)
end



local SHADES = { [0] = "e3d5b0", "7dffb8", "52c8ff", "ff7de3", "ff5a36" }       -- RolledGearTable.h, Color()
local function Hex(r, g, b) return ("%02x%02x%02x"):format(r * 255 + 0.5, g * 255 + 0.5, b * 255 + 0.5) end

-- The plates on screen: how many, and the shade of the tag on that of my target (others walk by, and some are Wildforged)
local function Plates()
    local count, shade, text = 0, nil, nil
    for _, frame in ipairs({ WorldFrame:GetChildren() }) do
        if frame:IsVisible() then
            local guid, _, r, g, b = CenturionNamePlateUnit(frame)
            if guid then
                count = count + 1
                if r and guid == UnitGUID("target") then shade = Hex(r, g, b) end
                local function Search(parent)
                    for _, region in ipairs({ parent:GetRegions() }) do
                        if region:GetObjectType() == "FontString" and region:GetText() == "Wildforged" and region:IsVisible() then text = Hex(region:GetTextColor()) end
                    end
                    for _, child in ipairs({ parent:GetChildren() }) do Search(child) end
                end
                if guid == UnitGUID("target") then Search(frame) end
            end
        end
    end
    return count, shade, text
end

local function Monsters()
    SetCVar("UnitNameNPC", "1") SetCVar("UnitNameOwn", "0")
    SetCVar("cameraSmoothTrackingStyle", "0")
    GM(".npc add 7432", 1.5)
    Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
    wait(0.5)
    heard = {}
    GM(".npc info", 0.6)                            -- eight yards south of it, looking at it
    for _, text in ipairs(heard) do
        local x, y, z = text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
        if x then GM((".go xyz %.1f %s %.1f 1 0"):format(tonumber(x) - 7, y, z:gsub("%.$", "") + 1), 1) break end
    end
    if not UnitExists("target") then Secure("TargetLastTarget()") end
    SetView(2) SetView(2)
    wait(1)
    local saved = GetCVar("centurionNameTags")
    for _, look in ipairs({ "floating", "stock plate", "thin", "block" }) do
        SetCVar("nameplateShowEnemies", look == "floating" and "0" or "1")
        SetCVar("nameplateShowFriends", look == "floating" and "0" or "1")
        local forever = look ~= "stock plate"
        if (CENTURION_FOREVER_NAMEPLATES.enabled ~= false) ~= forever then CenturionForeverNameplatesCheck:Click() end
        if look == "thin" or look == "block" then SlashCmdList.CENTURIONFOREVERPLATES("style " .. look) end
        for rarity = 0, 4 do
            GM(".rolled monster " .. rarity, 1.2)
            local count, shade, text = Plates()
            if look ~= "floating" then
                local wanted = rarity > 0 and SHADES[rarity] or nil
                Check(count > 0 and shade == wanted and text == wanted, ("%s, rarity %d: %d plates, tag %s, text %s"):format(look, rarity, count, tostring(shade), tostring(text)))
            end
            if rarity ~= 2 then Shot(look .. " " .. rarity) end
        end
        SetCVar("centurionNameTags", "0")
        wait(0.6)
        local _, shade, text = Plates()
        Check(shade == nil and text == nil, look .. ": none with the option off")
        if look == "floating" then Shot("floating, option off") end
        SetCVar("centurionNameTags", "1")
    end
    SetCVar("centurionNameTags", saved or "1")
    SlashCmdList.CENTURIONFOREVERPLATES("style thin")
    GM(".npc delete", 0.6)
end

local PRIMARY = { Strength = true, Agility = true, Stamina = true, Intellect = true, Spirit = true }
local function Tooltips()
    local white, green = 0, 0
    for _, entry in ipairs({ 302461, 302462, 302463, 302464, 302462, 302463 }) do GM(".additem " .. entry, 0.6) end
    local shot
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            local entry = GetContainerItemID(bag, slot)
            if entry and entry > 302460 and entry <= 302464 then
                local primary, other = 0, 0
                Lines(function(tip) tip:SetBagItem(bag, slot) end)
                for line = 2, GameTooltip:NumLines() do
                    local at = _G["GameTooltipTextLeft" .. line]
                    local stat = (at:GetText() or ""):match("^%+[%d%.]+ (%a+)$")
                    local shade = Hex(at:GetTextColor())
                    if stat and PRIMARY[stat] then
                        primary = primary + 1
                        if shade ~= "ffffff" then Check(false, at:GetText() .. " is " .. shade) end
                    elseif (at:GetText() or ""):find("^%+[%d%.]+%%? ") then
                        other = other + 1
                        if shade ~= "00ff00" then Check(false, at:GetText() .. " is " .. shade) end
                    end
                end
                white, green = white + primary, green + other
                if primary > 0 and other > 0 and not shot then shot = true Shot("tooltip") end
            end
        end
    end
    GameTooltip:Hide()
    Check(white > 3 and green > 3, white .. " primary stats are white, " .. green .. " others green")
end

local function PutUp(entry)
    local bag, slot = Find(entry)
    Secure(("PickupContainerItem(%d, %d) ClickAuctionSellItemButton() ClearCursor()"):format(bag, slot))
    wait(0.8)
    Secure("StartAuction(100000, 200000, 1, 1, 1)")
    wait(1.5)
end
local function Auctions()
    GM(".modify money 9000000", 0.6)
    GM(".additem 6096", 0.6) GM(".additem 6096", 0.6)
    GM(".npc add temp 8661", 1.5)
    Secure('TargetUnit("Auctioneer Beardo")')
    wait(0.5)
    Secure('InteractUnit("target")')
    wait(2)
    if not Check(AuctionFrame and AuctionFrame:IsShown(), "the auction house opens") then return end
    AuctionFrameTab3:Click()
    wait(0.5)
    for _, entry in ipairs({ 302461, 302462, 302464, 6096, 6096 }) do PutUp(entry) end
    AuctionFrameTab1:Click()
    wait(0.5)
    local check = CenturionWildforgedCheckButton
    if not Check(check and check:IsVisible(), "the check button is there") then return end
    Shot("browse, empty")
    local function Search(label)
        for _ = 1, 40 do if CanSendAuctionQuery() then break end wait(0.25) end
        BrowseSearchButton:Click()
        wait(2.5)
        local ours, others = 0, 0
        for row = 1, GetNumAuctionItems("list") do
            local link = GetAuctionItemLink("list", row)
            local entry = link and tonumber(link:match("item:(%d+)"))
            if entry and entry >= 300000 and entry < 305200 then ours = ours + 1 elseif entry then others = others + 1 end
        end
        local _, total = GetNumAuctionItems("list")
        Log(("%s: %d Wildforged, %d others, %d in all"):format(label, ours, others, total))
        return ours, others, total
    end
    local ours, others, all = Search("everything")
    Check(ours > 0 and others > 0 and all >= 5, "without it the house shows everything")
    local mine = GetAuctionItemInfo("owner", 1)
    BrowseName:SetText(mine)
    ours = Search(mine)
    Check(ours >= 1, "found by its name")
    BrowseName:SetText("")
    check:Click()
    local only, none, total = Search("checked")
    Check(only >= 3 and none == 0 and total < all, "with it only Wildforged gear")
    Shot("browse, only Wildforged")
    BrowseName:SetText("Shirt")
    only, none = Search("checked, Shirt")
    Check(only == 0 and none == 0, "together with a name it does not have")
    BrowseName:SetText(mine)
    only, none = Search("checked, " .. mine)
    Check(only >= 1 and none == 0, "and with one it has")
    BrowseName:SetText("")
    BrowseResetButton:Click()
    Check(not check:GetChecked(), "Reset clears it")
    ours, others, total = Search("after Reset")
    Check(total == all, "and everything is back")
    for at = GetNumAuctionItems("owner"), 1, -1 do Secure(("CancelAuction(%d)"):format(at)) wait(0.8) end
    CloseAuctionHouse()
end

local function Script()
    wait(4)
    Clean()
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end      -- a test before this one may have died
    GM(".gm on")
    Monsters()
    Tooltips()
    Auctions()
    GM(".npc delete", 0.6)
    Clean()
    GM(".save", 1)
end

local script = coroutine.create(function() Script() Log("done") wait(1) ForceQuit() end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
