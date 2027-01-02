-- Auto Auction against CenturionDev: fills the bags with gear and sells it, first by deposit, then undercutting, and times both.
-- Madosprobe, -Map 1 -Place '1667.2,-4460.8,20.4,4.85' (Auctioneer Wabang, Orgrimmar), about 2 min, no setup script (the test
-- account is a GM on the dev realm). The auctions stay up on the dev realm and come back by mail.
-- To compare with another version of the module, load that one after setting MADOS_OLD_AA to the /aa of the first.
local PLAIN = { 816, 820, 826, 827, 872, 885, 886, 888, 890, 897, 911, 913, 914, 920, 935, 936, 1009, 1076, 1116, 1121, 1155, 1172, 1190, 1211, 1214, 1215, 1218, 1219, 1220, 1264, 1273, 1275, 1276, 1280, 1282, 1287, 1292, 1296, 1297, 1299, 1300, 1303 }
local SUFFIXED = { 863, 864, 865, 866, 1207, 1608, 1613, 1625 }
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f AUCTION %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end        -- the login screen's, in every test of this realm
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
local Secure = MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(limit, test)
    local stop = GetTime() + limit
    while GetTime() < stop do if test() then return true end wait(0.02) end
    return test()
end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.3) end

local printed = {}
hooksecurefunc(DEFAULT_CHAT_FRAME, "AddMessage", function(_, text)
    if type(text) == "string" and text:find("Auto Auction", 1, true) then
        printed[#printed + 1] = text
        Log((text:gsub("|", "!")))
    end
end)
local errors = CreateFrame("Frame")
errors:RegisterEvent("UI_ERROR_MESSAGE")
errors:SetScript("OnEvent", function(_, _, text) Log("UI_ERROR_MESSAGE " .. tostring(text)) end)
local sent, prices, searches = {}, {}, {}
hooksecurefunc("StartAuction", function(bid, buyout) sent[#sent + 1] = GetTime() prices[#prices + 1] = buyout end)
hooksecurefunc("QueryAuctionItems", function(name) searches[#searches + 1] = name end)

local WANTED = {}
for _, list in ipairs({ PLAIN, SUFFIXED }) do for _, id in ipairs(list) do WANTED[id] = true end end
local function InBags()
    local count = 0
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do if WANTED[GetContainerItemID(bag, slot) or 0] then count = count + 1 end end
    end
    return count
end
local function Clean()                              -- what a run that broke off left behind
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if WANTED[GetContainerItemID(bag, slot) or 0] then
                Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot))
                wait(0.05)
            end
        end
    end
    wait(1)
end
local function Fill()
    for _, list in ipairs({ PLAIN, SUFFIXED }) do for _, id in ipairs(list) do GM(".additem " .. id, 0.12) end end
    wait(1.5)
    return InBags()
end
local function OpenHouse()
    if AuctionFrame and AuctionFrame:IsShown() then return true end
    GM(".go xyz 1667.6 -4463.3 20.5 1", 2)          -- beside the auctioneer: the counter keeps anyone in front too far away
    Secure('TargetUnit("Auctioneer Wabang")')
    wait(0.3)
    Secure('InteractUnit("target")')
    Until(4, function() return (AuctionFrame and AuctionFrame:IsShown()) or GossipFrame:IsShown() end)
    if GossipFrame:IsShown() then Secure("SelectGossipOption(1)") end
    return Until(4, function() return AuctionFrame and AuctionFrame:IsShown() end)
end

local function Sell(aa, label)
    local items = Fill()
    Check(items >= 30, ("%s: %d items in the bags"):format(label, items))
    if not Check(OpenHouse(), label .. ": the auction house is open") then
        SetMapToCurrentZone()
        Log(("target %s at %s, %.3f %.3f"):format(tostring(UnitName("target")), GetMinimapZoneText(), GetPlayerMapPosition("player")))
        Screenshot()
        wait(1)
        error("no auction house")
    end
    wait(1)
    printed, sent, prices, searches = {}, {}, {}, {}
    local start = GetTime()
    aa("sell")
    local done = Until(110, function() return printed[#printed] and printed[#printed]:find("Posted %d+ auction") end)
    local took = GetTime() - start
    Screenshot()
    wait(1.5)
    local count = done and tonumber(printed[#printed]:match("Posted (%d+) auction"))
    Log(("TIME %s: %d items in %.1f s, %d posts sent, %d searches"):format(label, items, took, #sent, #searches))
    Check(count == items and #sent == items, ("%s: every item posted once (says %s)"):format(label, tostring(count)))
    Check(InBags() == 0, label .. ": none left in the bags")
    Check(GetNumAuctionItems("owner") > 0, ("%s: %d auctions of our own listed"):format(label, GetNumAuctionItems("owner")))
    return took
end

local function Script()
    wait(4)
    GM(".revive", 1)
    GM(".gm on")
    GM(".modify money 10000000", 0.5)
    local mine = {}
    for bag = 1, 4 do                               -- bags of our own, gone again at the end
        if GetContainerNumSlots(bag) == 0 then
            GM(".additem 14156", 0.8)
            for slot = 1, GetContainerNumSlots(0) do
                if GetContainerItemID(0, slot) == 14156 then
                    Secure(("PickupContainerItem(0, %d) PutItemInBag(%d)"):format(slot, ContainerIDToInventoryID(bag)))
                    wait(0.8)
                    break
                end
            end
            if GetContainerNumSlots(bag) > 0 then mine[#mine + 1] = bag end
        end
    end

    Clean()
    Check(InBags() == 0, "the bags start without test items")
    local aa = SlashCmdList["CENTURIONAUTOAUCTION"]
    aa("reset")
    aa("rarity 2 3")
    local before = MADOS_OLD_AA and Sell(MADOS_OLD_AA, "old, by deposit")
    local deposit = Sell(aa, "by deposit")
    Check(deposit and deposit < 10, "a full bag by deposit takes less than 10 s")
    if before and deposit then Check(deposit < before / 4, ("at least four times as fast: %.1f s, was %.1f s"):format(deposit, before)) end

    aa("undercut on")
    before = MADOS_OLD_AA and Sell(MADOS_OLD_AA, "old, undercutting")
    local undercut = Sell(aa, "undercutting")
    for _, name in ipairs(searches) do Log("searched " .. name) end
    if before and undercut then Check(undercut < before, ("undercutting too: %.1f s, was %.1f s"):format(undercut, before)) end
    aa("reset")

    CloseAuctionHouse()
    wait(0.5)
    for _, bag in ipairs(mine) do
        Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(ContainerIDToInventoryID(bag)))
        wait(0.6)
    end
    GM(".gm off")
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
MadosSelfTestScenario = { {"wait", 290}, {"quit"} }
