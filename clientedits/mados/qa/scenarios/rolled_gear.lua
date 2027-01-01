-- Rolled gear and monster rarity on the private test realm (tools/tanaris/realm/rts-qa.ps1), with the realm's
-- Centurion.RolledGear.Enable = 1, Centurion.MonsterRarity.Enable = 1 and Drop.Normal = 100, the items of
-- tools/rolledgear/make_items.py in its database, and -Pack an archive with the Item.dbc of the same run.
-- Checks: names, links, tooltips; what the server adds up against what the tooltips say; off and on again; monsters;
-- what they drop. In the wild, away from guards who would share the kill: -Map 1 -Place '7766.5,-4100.8,697.6,2.66'. "shot N" lines name the pictures. rolled_gear_after.lua goes on with the same character.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f ROLLED %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.5)
end

local heard = {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM")
ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:RegisterEvent("CHAT_MSG_LOOT")
ears:SetScript("OnEvent", function(_, event, text)
    table.insert(heard, text)
    Log(event:sub(1, 13) .. " " .. tostring(text):gsub("|", "!"))
end)
local function GM(text, seconds)
    heard = {}
    SendChatMessage(text, "SAY")
    wait(seconds or 0.6)
end

local function Lines(tip)
    local out = {}
    for i = 1, tip:NumLines() do
        local line = _G[tip:GetName() .. "TextLeft" .. i]
        table.insert(out, { text = line:GetText() or "", color = { line:GetTextColor() } })
    end
    return out
end
-- "+12.7 Strength" and "3.6% less damage taken" are added up by the words around the number
local function Add(sum, text)
    local number = text:match("^%+?(%d+%.?%d*)")
    if not number then return end
    if not (text:find("^%+") or text:find("less .* taken$")) then return end
    local key = text:gsub("%d+%.?%d*", "#", 1)
    sum[key] = (sum[key] or 0) + tonumber(number)
end
local function Find(entry)
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if GetContainerItemID(bag, slot) == entry then return bag, slot end
        end
    end
end

local SHADES = { [0] = "ffe3d5b0", "ff7dffb8", "ff52c8ff", "ffff7de3", "ffff5a36" }
local WEAR = { 302464, 302663, 303262, 303363, 303464, 304363, 302262 }     -- helm, chest, cloak, neck, ring, 2H axe, mail legs
local JUST_LOOK = { 300060, 303664, 304763, 305161, 305062 }     -- a white hood, a shield, a staff, a wand, a crossbow

local function Stats()
    local out = {}
    for stat = 1, 5 do out[stat] = select(2, UnitStat("player", stat)) end
    out.dodge, out.crit, out.health = GetDodgeChance(), GetCritChance(), UnitHealthMax("player")
    return out
end
local function Say(label, s)
    Log(("%s: str %d agi %d sta %d int %d spi %d, dodge %.2f, crit %.2f, health %d"):format(label, s[1], s[2], s[3], s[4], s[5], s.dodge, s.crit, s.health))
end

local function Look(entry)
    local bag, slot = Find(entry)
    Check(bag ~= nil, "got " .. entry)
    if not bag then return end
    local link = GetContainerItemLink(bag, slot)
    local rarity = entry % 5
    local seed = tonumber(link:match("item:%d+:%-?%d+:%-?%d+:%-?%d+:%-?%d+:%-?%d+:(%-?%d+)"))
    Log(("%d seed %s %s"):format(entry, tostring(seed), link:gsub("|", "!")))
    Check(link:find("|c" .. SHADES[rarity], 1, true) == 1, "its link has the shade of rolled gear")
    Check(seed and seed > 0, "it has a seed")
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER")
    GameTooltip:SetBagItem(bag, slot)
    local sum, rolls = {}, 0
    local lines = Lines(GameTooltip)
    for i, line in ipairs(lines) do
        Log("    " .. line.text)
        Add(sum, line.text)
    end
    for _ in pairs(sum) do rolls = rolls + 1 end
    Check(link:find("[" .. lines[1].text .. "]", 1, true) ~= nil, "the tooltip and the link name it alike")
    Check(lines[2].text == "Wildforged", "the line under its name says Wildforged")
    if rarity == 0 then Check(rolls == 0, "a white one has no bonuses") else Check(rolls > 0, "it has bonuses") end
    Shot(lines[1].text)
    -- the same through its link, as in chat or at the auction house
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER")
    GameTooltip:SetHyperlink(link:match("|H(.-)|h"))
    local other = {}
    for _, line in ipairs(Lines(GameTooltip)) do Add(other, line.text) end
    local same = true
    for key, value in pairs(sum) do if other[key] ~= value then same = false end end
    for key in pairs(other) do if not sum[key] then same = false end end
    Check(same, "its link tells the same bonuses")
    GameTooltip:Hide()
    return sum
end

local function Totals()
    GM(".rolled totals", 0.8)
    local sum = {}
    for i = 2, #heard do Add(sum, heard[i]) end
    return sum, heard[1]
end
local function Same(a, b)
    local fine = true
    for key, value in pairs(a) do
        if math.abs((b[key] or 0) - value) > 0.051 then fine = false Log(("    %s: tooltips %.1f, server %.1f"):format(key, value, b[key] or 0)) end
    end
    for key, value in pairs(b) do
        if not a[key] then fine = false Log(("    %s: only the server has it, %.1f"):format(key, value)) end
    end
    return fine
end

-- What an earlier run left on the character would count too
local function Clean()
    local function Rolled(id) return id and id >= 300000 and id < 306000 end
    for slot = 1, 18 do
        if Rolled(GetInventoryItemID("player", slot)) then
            Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(slot))
            wait(0.4)
            Check(not Rolled(GetInventoryItemID("player", slot)), "took off " .. slot)
        end
    end
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if Rolled(GetContainerItemID(bag, slot)) then
                Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot))
                wait(0.25)
            end
        end
    end
    wait(1)
end

local function Items()
    for _, entry in ipairs(WEAR) do if not Find(entry) then GM(".additem " .. entry, 0.4) end end
    for _, entry in ipairs(JUST_LOOK) do if not Find(entry) then GM(".additem " .. entry, 0.4) end end
    wait(2)
    local worn = {}
    for i = 1, 19 do if GetInventoryItemID("player", i) and GetInventoryItemID("player", i) >= 300000 and GetInventoryItemID("player", i) < 306000 then Log("already worn: " .. i) end end
    local before = Stats()
    Say("before", before)
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end      -- a test before this one may have died
    GM(".gm on")
    for _, entry in ipairs(JUST_LOOK) do Look(entry) end
    local expected = {}
    for _, entry in ipairs(WEAR) do
        for key, value in pairs(Look(entry) or {}) do expected[key] = (expected[key] or 0) + value end
    end
    ToggleBackpack()
    wait(1)
    Shot("the bag")
    ToggleBackpack()
    local empty = Totals()
    Check(next(empty) == nil, "nothing counts in the bags")

    for _, entry in ipairs(WEAR) do
        Secure(("EquipItemByName(%d)"):format(entry))
        wait(0.4)
        if StaticPopup1:IsShown() then StaticPopup1Button1:Click() end      -- "this item will become soulbound"
        wait(0.4)
        Check(IsEquippedItem(entry), "wears " .. entry)
    end
    wait(1)
    local server, head = Totals()
    Log(tostring(head))
    Check(Same(expected, server), "the server adds up what the tooltips say")
    local after = Stats()
    Say("dressed", after)
    ToggleCharacter("PaperDollFrame")
    wait(1.5)
    Shot("dressed")
    ToggleCharacter("PaperDollFrame")

    -- one off and on again changes the stats by the same and back
    Secure("PickupInventoryItem(1) PutItemInBackpack()")
    wait(1)
    Say("without the helm", Stats())
    Secure("EquipItemByName(302464)")
    wait(1.2)
    local again = Stats()
    Say("with it", again)
    local fine = true
    for key, value in pairs(after) do if math.abs(again[key] - value) > 0.02 then fine = false end end
    Check(fine, "off and on again gives the same stats")
end

local function Monsters()
    GM(".npc add 7432", 1.5)
    Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
    wait(0.5)
    Log("target " .. tostring(UnitName("target")))
    for rarity = 0, 4 do
        GM(".rolled monster " .. rarity, 1.2)
        local name, rank = UnitName("target"), UnitClassification("target")
        GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
        GameTooltip:SetPoint("CENTER")
        GameTooltip:SetUnit("target")
        local lines = Lines(GameTooltip)
        for _, line in ipairs(lines) do Log("    " .. line.text) end
        Log(("rarity %d: %s, %s, health %d, level line, scale"):format(rarity, tostring(name), tostring(rank), UnitHealthMax("target")))
        Check(rank == (rarity > 0 and "rare" or "normal"), "it shows as " .. (rarity > 0 and "rare" or "normal"))
        local mods = 0
        for _, line in ipairs(lines) do if line.text:find("^%a[%a ]*: ") then mods = mods + 1 end end
        Check(mods == rarity and (rarity == 0) == (name == "Frostsaber Stalker"), "it has " .. rarity .. " modifiers")
        Check(name == lines[1].text:gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", ""), "the tooltip names it alike")
        Check((lines[1].text:match("|c(%x%x%x%x%x%x%x%x)") or "") == (rarity > 0 and SHADES[rarity] or ""), "in the shade of its rarity")
        Shot("monster " .. rarity)
        GameTooltip:Hide()
    end
    -- what it drops
    heard = {}
    GM(".npc info", 0.6)                            -- it may have walked away: to its side first
    for _, text in ipairs(heard) do
        local x, y, z = text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
        if x then GM((".go xyz %s %s %.1f 1"):format(x, y, z:gsub("%.$", "") + 0.5), 0.8) break end
    end
    GM(".gm off")
    SetCVar("autoLootDefault", "0")                 -- or the window is empty before anybody looks
    if not UnitExists("target") then Secure("TargetLastTarget()") end
    GM(".damage " .. UnitHealth("target"), 0.5)     -- a blow of my own: what .die kills is nobody's and has no loot
    for try = 1, 5 do
        Log(("corpse: exists %s, dead %s, tapped %s by us %s, near %s"):format(tostring(UnitExists("target")), tostring(UnitIsDead("target")),
            tostring(UnitIsTapped("target")), tostring(UnitIsTappedByPlayer("target")), tostring(CheckInteractDistance("target", 3))))
        if not UnitExists("target") then Secure("TargetLastTarget()") end
        Secure('InteractUnit("target")')
        wait(1)
        if GetNumLootItems() > 0 then break end
    end
    local rolled = 0
    for slot = 1, GetNumLootItems() do
        local link = GetLootSlotLink(slot)
        Log("loot " .. tostring(link and link:gsub("|", "!") or select(2, GetLootSlotInfo(slot))))
        local entry = link and tonumber(link:match("item:(%d+)"))
        if entry and entry >= 300000 and entry < 306000 then rolled = rolled + 1 end
    end
    Check(rolled >= 1, "an orange monster drops rolled gear: " .. rolled)
    Shot("loot")
    for slot = GetNumLootItems(), 1, -1 do LootSlot(slot) wait(0.4) ConfirmLootSlot(slot) end
    wait(1.5)
    CloseLoot()
    Secure("TargetLastTarget()")
    GM(".npc delete", 0.5)
    GM(".gm on")

    -- a pack of them as the world makes them
    local kinds = {}
    for i = 1, 12 do GM(".npc add " .. (i % 2 == 0 and 7446 or 7434), 0.3) end
    wait(1.5)
    Shot("a pack")
    for i = 1, 40 do
        Secure("TargetNearestEnemy()")
        wait(0.15)
        if UnitExists("target") and not UnitIsDead("target") and UnitLevel("target") >= 57 then
            local name = UnitName("target")
            kinds[UnitGUID("target")] = name
            local guid = UnitGUID("target")
            Log(("spawned: %s, %d health"):format(name, UnitHealthMax("target")))
            GM(".npc delete", 0.25)
        end
        if i % 10 == 0 then wait(0.3) end
    end
    local all, rare = 0, 0
    for _, name in pairs(kinds) do all = all + 1 if name ~= "Rabid Shardtooth" and name ~= "Frostsaber Pride Watcher" then rare = rare + 1 end end
    Log(("%d of %d spawned with a rarity"):format(rare, all))
    GM(".gm off")
end

local script = coroutine.create(function()
    wait(4)
    Clean()
    Items()
    Monsters()
    wait(1)
    Log("done")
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
MadosSelfTestScenario = { {"wait", 400}, {"quit"} }
