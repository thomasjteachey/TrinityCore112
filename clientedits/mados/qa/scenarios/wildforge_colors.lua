-- The shades of Wildforged gear in every window that colours an item by its quality, on the private test realm: what
-- wildforge_orbs.lua needs, and the client's GetWildforgedColor. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f COLORS %s"):format(GetTime(), text)) end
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


-- What chat shows, after its filters
local shown = {}
hooksecurefunc(ChatFrame1, "AddMessage", function(_, text) table.insert(shown, tostring(text)) end)
local function Color(link) return link and link:match("^|cff(%x%x%x%x%x%x)") or "none" end
local function ShownColor(link)
    local item = link:match("|H(.-)|h")
    for at = #shown, 1, -1 do
        local from = shown[at]:find("|H" .. item .. "|h", 1, true)
        if from then return shown[at]:sub(from - 6, from - 1):lower() end
    end
    return "not shown"
end


local SHADES = { [0] = "e3d5b0", "7dffb8", "52c8ff", "ff7de3", "ff5a36" }       -- RolledGearTable.h, Color()
local function Hex(r, g, b) return ("%02x%02x%02x"):format(r * 255 + 0.5, g * 255 + 0.5, b * 255 + 0.5) end
-- What a text is painted in: the last colour somebody gave it
local painted = {}
local function Watch(region)
    if region and not painted[region] then
        painted[region] = "never painted"
        hooksecurefunc(region, "SetVertexColor", function(self, r, g, b) painted[self] = Hex(r, g, b) end)
    end
    return region
end
local function Is(region, entry, label)
    Check(painted[region] == SHADES[entry % 5], label .. ": " .. entry .. " is " .. tostring(painted[region]) .. ", its shade is " .. SHADES[entry % 5])
end
local function PutUp(entry)
    local bag, slot = Find(entry)
    Secure(("PickupContainerItem(%d, %d) ClickAuctionSellItemButton() ClearCursor()"):format(bag, slot))
    wait(0.8)
end

local function Script()
    wait(4)
    Clean()
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end      -- a test before this one may have died
    GM(".gm on")
    for rarity = 0, 4 do
        local r, g, b, hex = GetWildforgedColor(302460 + rarity)
        Check(r and Hex(r, g, b) == SHADES[rarity] and hex == "|cff" .. SHADES[rarity], "the client knows the shade of rarity " .. rarity)
    end
    Check(GetWildforgedColor(25) == nil and GetWildforgedColor(nil) == nil and GetWildforgedColor("nothing") == nil and GetWildforgedColor(305901) == nil, "and none for anything else")
    Check(select(4, GetWildforgedColor("|cff000000|Hitem:302463:0:0|h[x]|h|r")) == "|cff" .. SHADES[3], "a link will do")

    -- Chat: whoever wrote the link, and a piece the client has never seen
    for _, entry in ipairs({ 302460, 302461, 302462, 302463, 302464 }) do GM(".additem " .. entry, 0.6) end
    GM(".additem 6096", 0.6)
    local line = {}
    for rarity = 0, 4 do table.insert(line, (GetContainerItemLink(Find(302460 + rarity)))) end
    shown = {}
    for rarity = 0, 4 do SendChatMessage(line[rarity + 1], "SAY") wait(0.6) end
    for rarity = 0, 4 do Check(ShownColor(line[rarity + 1]) == SHADES[rarity], "chat: rarity " .. rarity .. " is " .. ShownColor(line[rarity + 1])) end
    local filters = ChatFrame_GetMessageEventFilters("CHAT_MSG_SYSTEM")
    local text = "|cff0070dd|Hitem:300512:0:0:0:0:0:77:0:0|h[Never seen]|h|r and |cffa335ee|Hitem:19019:0:0:0:0:0:0:0:0|h[Other]|h|r"
    for _, filter in ipairs(filters or {}) do
        local _, changed = filter(ChatFrame1, "CHAT_MSG_SYSTEM", text)
        text = changed or text
    end
    Check(text:find("|cff" .. SHADES[2] .. "|Hitem:300512", 1, true) ~= nil and not text:find(SHADES[2] .. "|Hitem:19019", 1, true), "chat: a piece not seen before too, other items not")
    Shot("chat")

    -- Bags
    Secure("OpenAllBags()")
    wait(1.5)
    local frame, borders = EnumerateFrames(), 0
    while frame do
        if frame.IconBorder and frame.bag and frame:IsVisible() then
            local entry = GetContainerItemID(frame.bag, frame:GetID())
            if entry and entry > 302460 and entry <= 302464 then
                borders = borders + 1
                Check(Hex(frame.IconBorder:GetVertexColor()) == SHADES[entry % 5], "bags: the border of " .. entry .. " is " .. Hex(frame.IconBorder:GetVertexColor()))
            end
        end
        frame = EnumerateFrames(frame)
    end
    Check(borders == 4, borders .. " borders in the bags")
    Shot("bags")
    Secure("CloseAllBags()")

    -- The character
    local pane = CENTURION_FOREVER_PANE_ENABLED
    CENTURION_FOREVER_PANE_ENABLED = true           -- the window that has borders
    Secure("EquipItemByName(302463)")
    wait(1.2)
    Secure('ToggleCharacter("PaperDollFrame")')
    wait(1.5)
    local border
    for _, region in ipairs({ CharacterHeadSlot:GetRegions() }) do
        if region:GetObjectType() == "Texture" and region:IsShown() and tostring(region:GetTexture()):find("UI%-ActionButton%-Border") then border = border or Hex(region:GetVertexColor()) end
    end
    Check(border == SHADES[3], "character: the border of the helm is " .. tostring(border))
    Shot("character")
    Secure('ToggleCharacter("PaperDollFrame")')
    CENTURION_FOREVER_PANE_ENABLED = pane

    -- Group loot and the master looter's question, with made-up loot: they need other people
    local link = line[3]
    local realInfo, realLink, realSlot, realTime = GetLootRollItemInfo, GetLootRollItemLink, GetLootSlotLink, GetLootRollTimeLeft
    GetLootRollItemInfo = function() return "Interface\\Icons\\INV_Helmet_01", "Rolled for", 1, 3, nil, 1, 1, 1 end
    GetLootRollItemLink = function() return link end
    GetLootRollTimeLeft = function() return 30000 end
    Watch(GroupLootFrame1Name)
    GroupLootFrame1.rollID, GroupLootFrame1.rollTime = 1, 60000
    GroupLootFrame1:Show()
    wait(0.5)
    Is(GroupLootFrame1Name, 302462, "a roll")
    Shot("roll")
    GroupLootFrame1:Hide()
    GetLootRollItemInfo, GetLootRollItemLink, GetLootRollTimeLeft = realInfo, realLink, realTime
    GetLootSlotLink = function() return link end
    LootFrame.selectedSlot, LootFrame.selectedQuality, LootFrame.selectedItemName = 1, 4, "Given Away"
    GroupLootDropDown_GiveLoot({ value = 1, GetText = function() return "Somebody" end })
    wait(0.3)
    local dialog = StaticPopup_Visible("CONFIRM_LOOT_DISTRIBUTION")
    local asks = dialog and _G[dialog .. "Text"]:GetText() or "no question"
    Check(asks:find("|cff" .. SHADES[2] .. "Given Away|r", 1, true) ~= nil and asks:find("Somebody", 1, true) ~= nil, "master looter: " .. asks:gsub("|", "!"))
    Shot("master looter")
    StaticPopup_Hide("CONFIRM_LOOT_DISTRIBUTION")
    GetLootSlotLink, LootFrame.selectedSlot = realSlot, nil

    -- The auction house
    GM(".modify money 9000000", 0.6)
    GM(".npc add temp 8661", 1.5)
    Secure('TargetUnit("Auctioneer Beardo")')
    wait(0.5)
    Secure('InteractUnit("target")')
    wait(2)
    if Check(AuctionFrame and AuctionFrame:IsShown(), "the auction house opens") then
        AuctionFrameTab3:Click()
        wait(0.5)
        Watch(AuctionsItemButtonName)
        for _, entry in ipairs({ 302461, 302462, 302464 }) do
            PutUp(entry)
            Is(AuctionsItemButtonName, entry, "to be put up")
            if entry == 302462 then Shot("auction, to be put up") end
            Secure("StartAuction(100000, 200000, 1, 1, 1)")
            wait(1.5)
        end
        PutUp(6096)
        Check(painted[AuctionsItemButtonName] == Hex(GetItemQualityColor(1)), "to be put up: an ordinary shirt is " .. tostring(painted[AuctionsItemButtonName]))
        Secure("ClickAuctionSellItemButton() ClearCursor()")
        for row = 1, NUM_AUCTIONS_TO_DISPLAY do Watch(_G["AuctionsButton" .. row .. "Name"]) end
        for row = 1, NUM_BROWSE_TO_DISPLAY do Watch(_G["BrowseButton" .. row .. "Name"]) end
        GetOwnerAuctionItems()
        wait(1.5)
        AuctionFrameAuctions_Update()
        local function Rows(list, prefix, rows)
            local count = 0
            for row = 1, rows do
                local at = GetAuctionItemLink(list, row)
                local entry = at and tonumber(at:match("item:(%d+)"))
                if entry and entry >= 300000 and entry < 305200 and _G[prefix .. row]:IsShown() then
                    count = count + 1
                    Is(_G[prefix .. row .. "Name"], entry, list)
                end
            end
            return count
        end
        Check(Rows("owner", "AuctionsButton", NUM_AUCTIONS_TO_DISPLAY) >= 3, "my auctions are listed")
        Shot("auctions, mine")
        AuctionFrameTab1:Click()
        wait(0.5)
        local mine = GetAuctionItemInfo("owner", 1)
        QueryAuctionItems(mine, nil, nil, 0, 0, 0, 0, 0, nil)
        wait(2)
        AuctionFrameBrowse_Update()
        Check(Rows("list", "BrowseButton", NUM_BROWSE_TO_DISPLAY) >= 1, "found in the house: " .. tostring(mine))
        Shot("auctions, found")
        for at = GetNumAuctionItems("owner"), 1, -1 do Secure(("CancelAuction(%d)"):format(at)) wait(0.8) end
        CloseAuctionHouse()
    end
    GM(".npc delete", 0.6)

    -- Loot of a creature
    GM(".npc add 7432", 1.5)
    Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
    wait(0.5)
    heard = {}
    GM(".npc info", 0.6)
    for _, said in ipairs(heard) do
        local x, y, z = said:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
        if x then GM((".go xyz %s %s %.1f 1"):format(x, y, z:gsub("%.$", "") + 0.5), 0.8) break end
    end
    for index = 1, LOOTFRAME_NUMBUTTONS do Watch(_G["LootButton" .. index .. "Text"]) end
    GM(".gm off")
    SetCVar("autoLootDefault", "0")                 -- or the window is empty before anybody looks
    if not UnitExists("target") then Secure("TargetLastTarget()") end
    GM(".damage " .. UnitHealth("target"), 0.8)
    for _ = 1, 5 do
        if not UnitExists("target") then Secure("TargetLastTarget()") end
        Secure('InteractUnit("target")')
        wait(1)
        if GetNumLootItems() > 0 then break end
    end
    local seen = 0
    for index = 1, LOOTFRAME_NUMBUTTONS do
        local button = _G["LootButton" .. index]
        local at = button:IsShown() and button.slot and GetLootSlotLink(button.slot)
        local entry = at and tonumber(at:match("item:(%d+)"))
        if entry and entry >= 300000 and entry < 305200 then seen = seen + 1 Is(_G["LootButton" .. index .. "Text"], entry, "loot") end
    end
    Check(seen > 0, seen .. " Wildforged in the loot window")
    Shot("loot")
    CloseLoot()
    Secure("TargetLastTarget()")
    GM(".npc delete", 0.5)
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
