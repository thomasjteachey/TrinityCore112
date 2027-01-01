-- The orbs for Wildforged gear on the private test realm (tools/tanaris/realm/rts-qa.ps1): needs what wildforge_ember.lua needs, and
-- Centurion.RolledGear.Orb.Quest = 100, .Orb.Ascension = 0, .Orb.Ascension.Hard = 100. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'.
-- Checks: what every orb says, refuses and does, in the bags and worn; the colour of links in chat; what quests give, and full bags.
-- wildforge_ember_after.lua goes on with the same character (the notes are for it, so they say EMBER).
local ORB = { anew = 305901, up = 305902, prefixes = 305903, suffixes = 305904, prefix = 305905, suffix = 305906 }
local ORDER = { "anew", "up", "prefixes", "suffixes", "prefix", "suffix" }
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f ORBS %s"):format(GetTime(), text)) end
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
    local item = link:match("|H(item:.-:.-:.-:.-:.-:.-:.-:)")          -- what comes after the number is the reader's level: the server writes 0
    for at = #shown, 1, -1 do
        local from = shown[at]:find("|H" .. item, 1, true)
        if from then return shown[at]:sub(from - 6, from - 1):lower() end
    end
    return "not shown"
end

-- An orb on something, clicked as a player does; what the server says about it
local function Use(orb, click)
    heard, errors = {}, {}
    local entry = ORB[orb]
    local before = GetItemCount(entry)
    Secure(('UseItemByName("%s")'):format(GetItemInfo(entry)))
    wait(0.3)
    local aiming = SpellIsTargeting()
    Secure(click)
    wait(0.5)
    local casting = UnitCastingInfo("player") ~= nil
    local till = GetTime() + 4
    while casting and GetTime() < till and GetItemCount(entry) == before and #errors == 0 do wait(0.1) end
    wait(0.4)
    if SpellIsTargeting() then Secure("SpellStopTargeting()") end
    ClearCursor()
    local report
    for _, text in ipairs(heard) do if text:find(" is now ", 1, true) or text:find(" has become ", 1, true) then report = text end end
    return before - GetItemCount(entry), report, aiming
end
local function Name(link) return link:match("%[(.-)%]") end
local function Entry(link) return tonumber(link:match("item:(%d+)")) end
-- "Swift Girdle of the Boar and Light": Swift Girdle, the Boar and Light (never for an orange item: those have names of their own)
local function Halves(link)
    local name = Name(link)
    local at = name:find(" of ", 1, true)
    return at and name:sub(1, at - 1) or name, at and name:sub(at + 4) or ""
end
local function Words(text)
    local count = 0
    for _ in text:gmatch("%S+") do count = count + 1 end
    return count
end

local function Apply(orb, label, click, link, set)
    local old = link()
    local used, report, aiming = Use(orb, click)
    local new = link()
    label = label .. ", " .. orb
    Check(aiming, label .. ": the orb asks for an item")
    if errors[1] and errors[1]:find("neither gain nor lose", 1, true) then       -- a green item with this one modifier: full, and its last
        Check(used == 0 and old == new and Entry(old) % 5 == 1, label .. ": nothing to add and nothing to spare, no orb used: " .. Name(old))
        return
    end
    if not Check(used == 1 and report ~= nil, label .. ": one orb used, and the server says what it did: " .. tostring(errors[1])) then return end
    Check(old ~= new, label .. ": " .. Name(old) .. " -> " .. Name(new))
    Check(Entry(new) == Entry(old) + (orb == "up" and 1 or 0), label .. ": entry " .. Entry(old) .. " -> " .. Entry(new))
    Check(report:find(Name(old), 1, true) == 1 and report:find("[" .. Name(new) .. "]", 1, true) ~= nil, label .. ": the report names both")
    Check(ShownColor(new) == Color(new):lower(), label .. ": its colour in the report is its own, " .. ShownColor(new) .. " and " .. Color(new))
    if orb == "anew" or orb == "up" then
        Check(Seed(new) >= 1 and Seed(new) <= 32767, label .. ": a number like a found item's, " .. Seed(new))
    else
        Check(Seed(new) < 0 or Seed(new) > 65535, label .. ": a list of modifiers, " .. Seed(new))
        Check((report:find("Lost: ", 1, true) or report:find("Gained: ", 1, true)) ~= nil, label .. ": what went and came")
        if Entry(new) % 5 ~= 4 then
            local before, suffixesBefore = Halves(old)
            local after, suffixesAfter = Halves(new)
            local ofPrefixes = orb == "prefix" or orb == "prefixes"
            if ofPrefixes then Check(suffixesBefore == suffixesAfter, label .. ": the suffixes stay: " .. suffixesAfter)
            else Check(before == after, label .. ": the prefixes stay: " .. after) end
            if orb == "prefixes" then Check(before ~= after, label .. ": other prefixes") end
            if orb == "suffixes" then Check(suffixesBefore ~= suffixesAfter, label .. ": other suffixes") end
            if orb == "prefix" then Check(math.abs(Words(before) - Words(after)) == 1, label .. ": one prefix more or less") end
        end
        local more, less = report:find("Gained: ", 1, true) ~= nil, report:find("Lost: ", 1, true) ~= nil
        if orb == "prefix" or orb == "suffix" then Check(more ~= less, label .. ": " .. (more and "one gained" or "one lost")) end
    end
    local lines = Lines(set)
    Check(lines[1] == Name(new), label .. ": tooltip and link name it alike")
    Check(Same(Sum(lines), Sum(Lines(function(tip) tip:SetHyperlink(new:match("|H(.-)|h")) end))), label .. ": its link tells the same")
    return new
end

local function Totals(label)
    local sum = {}
    for at = 1, 18 do
        local link = GetInventoryItemLink("player", at)
        if link and Entry(link) >= 300000 and Entry(link) < 305200 then
            for key, value in pairs(Sum(Lines(function(tip) tip:SetInventoryItem("player", at) end))) do
                if not key:find("Armor") and not key:find("Damage$") or key:find("Spell Damage") then sum[key] = (sum[key] or 0) + value end
            end
        end
    end
    GM(".rolled totals", 0.8)
    table.remove(heard, 1)
    Check(Same(sum, Sum(heard)), label .. ": the server counts what the tooltips say")
end

local function Orbs()
    local have = {}
    for key, entry in pairs(ORB) do have[key] = GetItemCount(entry) end
    return have
end
-- Takes a quest, does it and hands it in, as if never done before; what orbs came of it
local function Quest(id)
    local before = Orbs()
    GM(".quest remove " .. id, 0.25)
    GM(".quest add " .. id, 0.25)
    GM(".quest complete " .. id, 0.25)
    GM(".quest reward " .. id, 0.5)
    local came, ups, which = 0, 0
    for key, count in pairs(Orbs()) do
        local more = count - before[key]
        if key == "up" then ups = more elseif more > 0 then came, which = came + more, key end
    end
    return came, ups, which
end

local function Script()
    wait(4)
    Clean()
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end      -- a test before this one may have died
    GM(".gm on")
    -- Others test with this character too, and its bags are full of their things: bags of our own, gone again at the end
    local mine = {}
    for bag = 1, 4 do
        if GetContainerNumSlots(bag) == 0 then
            GM(".additem 14156", 0.8)
            local from, slot = Find(14156)
            if from then
                Secure(("PickupContainerItem(%d, %d) PutItemInBag(%d)"):format(from, slot, ContainerIDToInventoryID(bag)))
                wait(0.8)
                if GetContainerNumSlots(bag) > 0 then table.insert(mine, bag) end
            end
        end
    end
    local room = 0
    for bag = 0, 4 do room = room + (GetContainerNumFreeSlots(bag)) end
    if not Check(room >= 20, "room in the bags: " .. room) then return end
    for _, key in ipairs(ORDER) do GM(".additem " .. ORB[key] .. " 40", 0.6) end
    wait(1)
    for _, key in ipairs(ORDER) do
        local bag, slot = Find(ORB[key])
        if not Check(bag ~= nil, "got orbs: " .. key) then return end
        local lines = Lines(function(tip) tip:SetBagItem(bag, slot) end)
        for _, line in ipairs(lines) do Log("    " .. line) end
        local all = table.concat(lines, "\n")
        Check(all:find("Use: ", 1, true) and all:find("Wildforged item", 1, true) and not all:find("Soulbound", 1, true) and not all:find("Binds", 1, true), key .. ": says what it does, does not bind")
        Check(select(8, GetItemInfo(ORB[key])) == 20 and GetItemIcon(ORB[key]) ~= nil, key .. ": stacks to 20, has a picture: " .. tostring(GetItemIcon(ORB[key])))
        Shot("orb " .. key)
    end
    GameTooltip:Hide()

    -- Refused, at no cost
    GM(".additem 25", 0.8)
    GM(".additem 303664", 0.8)
    GM(".additem 303660", 0.8)
    local function Refused(orb, entry)
        local bag, slot = Find(entry)
        local used, report = Use(orb, ("UseContainerItem(%d, %d)"):format(bag, slot))
        Check(used == 0 and not report and errors[1] ~= nil, orb .. " refused on " .. entry .. ": " .. tostring(errors[1]))
        wait(2.5)                                   -- the client says the same thing about a spell only once in 3 seconds
    end
    for _, key in ipairs(ORDER) do Refused(key, 25) end
    Refused("up", 303664)                       -- orange already
    for _, key in ipairs({ "anew", "prefixes", "suffixes", "prefix", "suffix" }) do Refused(key, 303660) end        -- white: nothing on it

    -- Chat keeps the shades of Wildforged gear, whoever wrote the link, and leaves other items theirs
    local apart = 0
    for _, entry in ipairs({ 302461, 303362, 303663, 303664 }) do
        if not Find(entry) then GM(".additem " .. entry, 0.8) end
        local link = GetContainerItemLink(Find(entry))
        local quality = select(3, GetItemInfo(entry))
        if Color(link):lower() ~= ITEM_QUALITY_COLORS[quality].hex:sub(5):lower() then apart = apart + 1 end
        shown = {}
        SendChatMessage("look " .. link, "SAY")
        wait(0.8)
        Check(ShownColor(link) == Color(link):lower(), "chat shows " .. entry .. " in " .. ShownColor(link) .. ", it is " .. Color(link))
    end
    Check(apart > 0, apart .. " of them have a colour no other item has")
    Shot("chat")

    -- In the bags
    for _, entry in ipairs({ 303663, 302461 }) do
        local bag, slot = Find(entry)
        local click = ("UseContainerItem(%d, %d)"):format(bag, slot)
        local function link() return GetContainerItemLink(bag, slot) end
        local function set(tip) tip:SetBagItem(bag, slot) end
        for try = 1, 2 do
            Apply("anew", entry .. " #" .. try, click, link, set)
            for _ = 1, 2 do
                local before, after = Halves(link())
                -- an orb for all of a kind is refused when there is none of it
                if Words(before) > 1 and Entry(link()) % 5 == 3 then Apply("prefixes", entry .. " #" .. try, click, link, set) end
                if after ~= "" then Apply("suffixes", entry .. " #" .. try, click, link, set) end
                Apply("prefix", entry .. " #" .. try, click, link, set)
                Apply("suffix", entry .. " #" .. try, click, link, set)
            end
        end
    end
    GameTooltip:Hide()
    Shot("used in bags")

    -- Worn: a white helm up to orange, an axe changed every way
    GM(".additem 302460", 0.8)
    GM(".additem 304363", 0.8)
    Secure("EquipItemByName(302460)") wait(1)
    Secure("EquipItemByName(304363)") wait(1)
    local function Worn(orb, at)
        Apply(orb, "worn " .. at, ("PickupInventoryItem(%d)"):format(at), function() return GetInventoryItemLink("player", at) end, function(tip) tip:SetInventoryItem("player", at) end)
        Totals("worn " .. at .. ", " .. orb)
    end
    for _ = 1, 4 do Worn("up", 1) end
    Check(Entry(GetInventoryItemLink("player", 1)) == 302464, "a white helm became an orange one")
    for _, orb in ipairs({ "prefixes", "suffixes", "prefix", "suffix", "anew", "up", "suffix", "prefix" }) do Worn(orb, 16) end
    Check(GetInventoryItemDurability(1) == select(2, GetInventoryItemDurability(1)), "the helm is whole")
    GameTooltip:Hide()
    Shot("worn")
    for _, at in ipairs({ 1, 16 }) do
        table.insert(MadosSelfTestLog, ("%.2f EMBER KEEP %d %s"):format(GetTime(), at, GetInventoryItemLink("player", at):match("item:[%d:%-]+")))
    end

    -- Quests. Room first: only the orbs stay
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            local id = GetContainerItemID(bag, slot)
            if id and (id == 25 or id >= 300000 and id < 305200) then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.25) end
        end
    end
    local seen, kinds = {}, 0
    for n = 1, 30 do
        local came, ups, which = Quest(6042)
        if n == 1 or came ~= 1 or ups ~= 0 then Check(came == 1 and ups == 0, "a quest gives one orb: " .. came .. ", and no ascension here: " .. ups) end
        if which then
            if not seen[which] then kinds = kinds + 1 end
            seen[which] = (seen[which] or 0) + 1
        end
    end
    for key, count in pairs(seen) do Log("    from quests: " .. key .. " " .. count) end
    Check(kinds >= 4, kinds .. " of the five kinds came")
    local came, ups = Quest(4132)
    Check(came == 1 and ups == 1, "a dungeon quest gives an orb and an ascension: " .. came .. ", " .. ups)
    came, ups = Quest(7)
    Check(came == 0 and ups == 0, "a grey quest gives none: " .. came .. ", " .. ups)
    came, ups = Quest(2749)
    Check(came == 0 and ups == 0, "a repeatable quest gives none: " .. came .. ", " .. ups)

    -- No room: by mail. The orbs themselves go first, or a new one would find its stack
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            local id = GetContainerItemID(bag, slot)
            if id and id >= 305900 and id <= 305906 then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.25) end
        end
    end
    local free = 0
    for bag = 0, 4 do free = free + (GetContainerNumFreeSlots(bag)) end
    GM(".additem 25 " .. free, 1.5)
    free = 0
    for bag = 0, 4 do free = free + (GetContainerNumFreeSlots(bag)) end
    came = Quest(6042)
    local mail = false
    for _, text in ipairs(heard) do mail = mail or text:find("by mail", 1, true) ~= nil end
    Check(free == 0 and came == 0 and mail, "full bags (" .. free .. " free): the orb goes by mail")
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if GetContainerItemID(bag, slot) == 25 then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.06) end
        end
    end
    wait(1)
    for bag = 0, 4 do                               -- what the quests gave, and the bags' other contents: all of it is from this test
        local ours = false
        for _, one in ipairs(mine) do ours = ours or one == bag end
        for slot = 1, GetContainerNumSlots(bag) do
            local id = GetContainerItemID(bag, slot)
            if id and (ours or id == 12059 or id == 9539) then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.2) end
        end
    end
    wait(0.5)
    for _, bag in ipairs(mine) do
        Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(ContainerIDToInventoryID(bag)))
        wait(0.6)
        Check(GetContainerNumSlots(bag) == 0, "our bag is gone again: " .. bag)
    end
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
MadosSelfTestScenario = { {"wait", 460}, {"quit"} }
