-- Wildforge Embers on the private test realm (tools/tanaris/realm/rts-qa.ps1): needs what rolled_gear.lua needs, out/ember.sql of
-- tools/rolledgear/make_ember.py in the realm's database, both its DBC files on the realm and in -Pack, and
-- Centurion.RolledGear.Ember = 100 beside Drop.Normal = 100. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'.
-- Checks: the ember itself; what it refuses; rerolls in the bags and on worn gear; names, links and totals after them; drops.
-- wildforge_ember_after.lua goes on with the same character.
local EMBER = 305900
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f EMBER %s"):format(GetTime(), text)) end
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

-- An ember on something: click is what a player's click on it does (in a bag that is UseContainerItem while a spell asks for an
-- item, see ContainerFrameItemButton_OnClick; picking the item up would end the spell)
local function Use(click)
    heard, errors = {}, {}
    local before = GetItemCount(EMBER)
    Secure(('UseItemByName("Wildforge Ember")'))
    wait(0.3)
    local aiming = SpellIsTargeting()
    Secure(click)
    wait(0.5)
    local casting = UnitCastingInfo("player") ~= nil
    local till = GetTime() + 4
    while casting and GetTime() < till and GetItemCount(EMBER) == before and #errors == 0 do wait(0.1) end
    wait(0.4)
    if SpellIsTargeting() then Secure("SpellStopTargeting()") end
    ClearCursor()
    local report
    for _, text in ipairs(heard) do if text:find(" is now ", 1, true) then report = text end end
    return before - GetItemCount(EMBER), report, aiming
end
-- "Swift Chain Girdle of the Boar: Swift (+1.1% run speed) is now Hasted (+1.1% attack and casting speed)."
local function Parts(report) return report:match("^(.-): ([^:]-) %((.-)%) is now (.-) %((.-)%)%.") end

local seen = { negative = 0, big = 0, rerolls = 0, prefix = 0, suffix = 0 }
local function Reroll(label, click, link, set)
    local old = link()
    local used, report, aiming = Use(click)
    local new = link()
    Check(aiming, label .. ": the ember asks for an item")
    if not Check(used == 1 and report ~= nil, label .. ": one ember used, and the server says what it did") then return end
    local name, gone, _, came, text = Parts(report)
    local seed = Seed(new)
    seen.rerolls = seen.rerolls + 1
    if seed < 0 then seen.negative = seen.negative + 1 end
    if seed > 65535 then seen.big = seen.big + 1 end
    Check(old ~= new and (seed < 0 or seed > 65535), label .. ": its number is another one, " .. seed)
    Check(old:find("[" .. name .. "]", 1, true) ~= nil, label .. ": the report names it as it was: " .. old:gsub("|", "!"))
    local lines = Lines(set)
    Check(new:find("[" .. lines[1] .. "]", 1, true) ~= nil, label .. ": tooltip and link name it alike")
    if Seed(old) and tonumber(old:match("item:(%d+)")) % 5 ~= 4 then
        Check(name:find(gone, 1, true) ~= nil and lines[1]:find(came, 1, true) ~= nil, label .. ": " .. gone .. " went, " .. came .. " came")
        local suffix = name:find(" of .*" .. gone:gsub("%-", "%%-")) ~= nil
        seen[suffix and "suffix" or "prefix"] = seen[suffix and "suffix" or "prefix"] + 1
    end
    local sum = Sum(lines)
    for line in (text .. ", "):gmatch("(.-), ") do
        local key, value = line:gsub("%d+%.?%d*", "#", 1), tonumber(line:match("%d+%.?%d*"))
        if line:find("^%+") then Check((sum[key] or 0) > value - 0.051, label .. ": the tooltip has " .. line) end
    end
    Check(Same(sum, Sum(Lines(function(tip) tip:SetHyperlink(new:match("|H(.-)|h")) end))), label .. ": its link tells the same")
    return new, sum
end

local function Script()
    wait(4)
    Clean()
    GM(".gm on")
    GM(".additem 305900 60", 1)
    local bag, slot = Find(EMBER)
    if not Check(bag ~= nil, "got embers") then return end
    local lines = Lines(function(tip) tip:SetBagItem(bag, slot) end)
    for _, line in ipairs(lines) do Log("    " .. line) end
    local all = table.concat(lines, "\n")
    Check(lines[1] == "Wildforge Ember" and all:find("Use: ", 1, true) and all:find("random modifier", 1, true), "the ember says what it does")
    Check(not all:find("Soulbound", 1, true) and not all:find("Binds", 1, true), "it does not bind")
    Check(select(8, GetItemInfo(EMBER)) == 20 and GetItemIcon(EMBER) ~= nil, "it stacks to 20 and has a picture: " .. tostring(GetItemIcon(EMBER)))
    Shot("ember")
    GameTooltip:Hide()

    -- What it does nothing to, at no cost: a plain item, a white piece, itself
    GM(".additem 25", 1)
    GM(".additem 300060", 1)
    for _, entry in ipairs({ 25, 300060 }) do
        bag, slot = Find(entry)
        local used, report, aiming = Use(("UseContainerItem(%d, %d)"):format(bag, slot))
        Check(aiming and used == 0 and not report and errors[1] ~= nil, "refused on " .. entry .. ": " .. tostring(errors[1]) .. ", aimed " .. tostring(aiming) .. ", used " .. used)
        Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot))
        wait(3.5)                                   -- the client says the same thing about a spell only once in 3 seconds
    end

    -- In the bags: a blue necklace, a purple shield, orange axes
    for _, entry in ipairs({ 303362, 303663, 304364, 304364 }) do GM(".additem " .. entry, 0.8) end
    local done = {}
    for _, entry in ipairs({ 303362, 303663, 304364, 304364 }) do
        bag, slot = Find(entry, done)
        done[bag * 100 + slot] = true
        for try = 1, entry == 304364 and 24 or 4 do
            -- the axes until numbers of both halves have come up: about one in six of theirs is below zero
            if try > 2 and entry == 304364 and seen.negative > 0 and seen.big > seen.negative then break end
            local new = Reroll(entry .. " #" .. try, ("UseContainerItem(%d, %d)"):format(bag, slot),
                function() return GetContainerItemLink(bag, slot) end, function(tip) tip:SetBagItem(bag, slot) end)
            if new and try == 1 then
                Shot("rerolled " .. entry)
                said = {}
                SendChatMessage(new, "SAY")
                wait(0.8)
                Check(said[1] and said[1]:find(new:match("|H(.-)|h"), 1, true) ~= nil, "the server lets its link through")
            end
        end
    end
    GameTooltip:Hide()

    -- Worn: a helm and an axe; what the server adds up is what the tooltips say, after every one
    GM(".additem 302463", 0.8)
    Secure("EquipItemByName(302463)") wait(1)
    Secure("EquipItemByName(304364)") wait(1)
    for _, worn in ipairs({ { 1, "helm" }, { 16, "axe" }, { 1, "helm again" } }) do
        Reroll(worn[2], ("PickupInventoryItem(%d)"):format(worn[1]), function() return GetInventoryItemLink("player", worn[1]) end,
            function(tip) tip:SetInventoryItem("player", worn[1]) end)
        local sum = {}
        for at = 1, 18 do                             -- others test with this character too: it may wear more than these two
            for key, value in pairs(Sum(Lines(function(tip) tip:SetInventoryItem("player", at) end))) do
                -- its armor and damage are the item's own
                if not key:find("Armor") and not key:find("Damage$") or key:find("Spell Damage") then sum[key] = (sum[key] or 0) + value end
            end
        end
        GM(".rolled totals", 0.8)
        table.remove(heard, 1)
        Check(Same(sum, Sum(heard)), worn[2] .. ": the server counts what the tooltips say")
    end
    GameTooltip:Hide()
    for _, at in ipairs({ 1, 16 }) do Log("KEEP " .. at .. " " .. GetInventoryItemLink("player", at):match("item:[%d:%-]+")) end
    Log(("%d rerolls: %d numbers below zero, %d above; %d prefixes, %d suffixes"):format(seen.rerolls, seen.negative, seen.big, seen.prefix, seen.suffix))
    Check(seen.negative > 0 and seen.big > 0, "both halves of the 32 bits came up")
    Check(seen.prefix > 0 and seen.suffix > 0, "prefixes and suffixes both get rerolled")
    GM(".save", 1)

    -- They drop
    GM(".npc add 7432", 1.5)          -- no summon: those drop nothing of ours
    Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
    wait(0.5)
    heard = {}
    GM(".npc info", 0.6)
    for _, text in ipairs(heard) do
        local x, y, z = text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
        if x then GM((".go xyz %s %s %.1f 1"):format(x, y, z:gsub("%.$", "") + 0.5), 0.8) break end
    end
    GM(".gm off")
    GM(".damage " .. UnitHealth("target"), 0.8)
    for _ = 1, 5 do
        if not UnitExists("target") then Secure("TargetLastTarget()") end
        Secure('InteractUnit("target")')
        wait(1)
        if GetNumLootItems() > 0 then break end
    end
    local embers = 0
    for at = 1, GetNumLootItems() do
        local link = GetLootSlotLink(at)
        Log("loot " .. tostring(link and link:gsub("|", "!") or select(2, GetLootSlotInfo(at))))
        if link and link:find("item:305900:", 1, true) then embers = embers + 1 end
    end
    Check(embers == 1, "a creature drops an ember: " .. embers)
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
MadosSelfTestScenario = { {"wait", 330}, {"quit"} }
