-- The stat changes under the equipped item, for random ("of the Eagle"), Wildforged and ordinary gear, on the private test
-- realm (tools/tanaris/realm/rts-qa.ps1 -Pack rolled.MPQ). Every item of a slot is worn in turn and the others are looked at,
-- in the bag and through their link: the changes shown must be what the two items' own tooltips say.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f COMPARE %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.4) end

-- slot, items: a random green, Wildforged ones, an ordinary one
local SLOTS = {
    { 5, { 14308, 14318, 300257, 300258 } },            -- chest, cloth
    { 18, { 13022, 305063, 305062, 15296 } },           -- ranged: the bow and the crossbow of the report
    { 11, { 19325, 303463, 303462, 12012 } },           -- rings: Don Julio's Band has crit and hit
}

local CRIT = "critical strike chance%"
local GROUPS = {
    [CRIT] = { "melee " .. CRIT, "ranged " .. CRIT, "spell " .. CRIT },
    ["melee and ranged " .. CRIT] = { "melee " .. CRIT, "ranged " .. CRIT },
    ["attack and casting speed%"] = { "melee attack speed%", "ranged attack speed%", "casting speed%" },
    ["damage%"] = { "melee damage%", "ranged damage%", "spell damage%" },
    ["damage taken%"] = { "physical damage taken%", "spell damage taken%" },
    ["Spell Power"] = { "Bonus Damage", "Bonus Healing" },
    ["Attack Power"] = { "Melee Attack Power", "Ranged Attack Power" },
}
local function Put(sum, key, value)
    for _, one in ipairs(GROUPS[key] or { key }) do sum[one] = (sum[one] or 0) + value end
end
local SAID = {
    { "^%(([%d%.]+) damage per second%)", "Damage Per Second" },
    { "^([%d%.]+) Armor$", "Armor" },
    { "^([%d%.]+)%% less (.* taken)$", nil, -1 },
    { "^Debuffs on you last ([%d%.]+)%% less", "duration of debuffs on you%", -1 },
    { "^Your debuffs last ([%d%.]+)%% longer", "duration of your debuffs%" },
    { "^Disarms on you last ([%d%.]+)%% less", "duration of disarms on you%", -1 },
    { "^Items you loot roll for rarity ([%d%.]+) more", "rarity rolls on items you loot" },
    { "^%+([%d%.]+) Spell Damage and Healing$", "Spell Power" },
    { "^%+([%d%.]+) Damage and Healing Spells$", "Spell Power" },
    { "^%+([%d%.]+) Healing$", "Bonus Healing" },
    { "^%+([%d%.]+) Healing Spells$", "Bonus Healing" },
    { "^%+([%d%.]+)%% Dodge$", "chance to dodge%" },
    { "^%+([%d%.]+)%% Block$", "chance to block%" },
    { "^Critical Hit %+([%d%.]+)%%$", "melee and ranged " .. CRIT },
    { "^%+(%d+) Beast Slaying$", "Damage to Beasts" },
    { "^%+(%d+) Damage$", "Weapon Damage" },
    { "^%+(%d+) mana every 5 sec", ITEM_MOD_POWER_REGEN0_SHORT },
    { "^%+(%d+) health every 5 sec", ITEM_MOD_HEALTH_REGEN_SHORT },
    { "^Equip: .* critical strike by ([%d%.]+)%%", "melee and ranged " .. CRIT },
    { "^Equip: .* chance to hit by ([%d%.]+)%%", "chance to hit%" },
    { "^Equip: %+(%d+) Attack Power", "Attack Power" },
    { "^%+([%d%.]+)%% (.+)$" },
    { "^%+([%d%.]+) (.+)$" },
}
local function Lines(tip)
    local out = {}
    for i = 1, tip:NumLines() do
        local text = (_G[tip:GetName() .. "TextLeft" .. i]:GetText() or ""):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", "")
        table.insert(out, text)
    end
    return out
end
local unread = {}      -- bonuses this test does not know how to read: a failed check may be its own fault then
local function Read(lines, last)
    local sum = {}
    for i = 1, last do
        local skill, points = lines[i]:match("^(.+) Skill %+(%d+)$")
        if skill then Put(sum, skill .. "s", tonumber(points)) end
        local known = skill
        for _, rule in ipairs(SAID) do
            local number, rest = lines[i]:match(rule[1])
            if number then
                local key = rule[2] or (rest .. (rule[1]:find("%%%%") and "%" or ""))
                Put(sum, key, tonumber(number) * (rule[3] or 1))
                known = true
                break
            end
        end
        if not known and lines[i]:find("%d") and (lines[i]:find("^Equip:") or lines[i]:find("^%+")) then unread[lines[i]] = true end
    end
    return sum
end
local function Changes(lines, from)
    local sum = {}
    for i = from + 1, #lines do
        local sign, number, percent, label = lines[i]:match("^([%+%-])([%d%.]+)(%%?) (.+)$")
        if number then Put(sum, label .. percent, tonumber(sign .. number)) elseif lines[i]:find("%S") then Log("    not read: " .. lines[i]) end
    end
    return sum
end

local function Find(entry)
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            if GetContainerItemID(bag, slot) == entry then return bag, slot end
        end
    end
end

local shots = 0
local function Look(entry, how, set)
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER")
    set()
    ShoppingTooltip1:Hide()
    ShoppingTooltip2:Hide()
    GameTooltip_ShowCompareItem(GameTooltip, 1)
    if entry ~= 0 then wait(0.05) end
    local new, worn = Lines(GameTooltip), Lines(ShoppingTooltip1)
    local at
    for i, text in ipairs(worn) do if text == ITEM_DELTA_DESCRIPTION then at = i end end
    local name = ("%s %s instead of %s"):format(how, new[1] or "?", worn[2] or "?")
    if not at then Check(false, name .. ": no stat changes shown") return end
    local a, b, shown = Read(new, #new), Read(worn, at - 1), Changes(worn, at)
    local fine = true
    local keys = {}
    for _, t in ipairs({ a, b, shown }) do for key in pairs(t) do keys[key] = true end end
    for key in pairs(keys) do
        local want, have = (a[key] or 0) - (b[key] or 0), shown[key] or 0
        if math.abs(want - have) > 0.11 then fine = false Log(("    %s: tooltips say %.1f, shown %.1f"):format(key, want, have)) end
    end
    if not fine then for text in pairs(unread) do Log("    this test cannot read: " .. text) end end
    unread = {}
    Check(fine, name)
    if how == "bag" then
        for i = at + 1, #worn do Log("    " .. worn[i]) end
        if shots < 8 then
            shots = shots + 1
            Log(("shot %d %s"):format(shots, name))
            Screenshot()
            wait(0.4)
        end
    end
    return new, worn
end

-- Random and Wildforged items need not be there to be looked at: the link says it all.
-- One random property for each kind of bonus there is, and sixty rolls of some Wildforged pieces.
-- Not the higher ones "of Regeneration" (2137 on): their text says 9 health and the game gives 14, or healing, and the changes show what is given.
local PROPERTIES = { 5, 6, 14, 15, 16, 29, 32, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 150, 1307, 1353, 1399, 1445, 1491, 1547, 1647, 1742, 1799, 1837, 1875, 1913, 1951, 1989, 2027, 2067, 2105, 2143 }
local ROLLS = { [5] = { 300257, 300258 }, [18] = { 305063 }, [11] = { 303463 } }
local function Links(slot)
    if slot == 5 then
        for _, property in ipairs(PROPERTIES) do
            Look(0, "property " .. property, function() GameTooltip:SetHyperlink(("item:14308:0:0:0:0:0:%d:0:60"):format(property)) end)
        end
        wait(0.05)
    end
    for _, entry in ipairs(ROLLS[slot]) do
        for seed = 101, 160 do
            Look(0, "seed " .. seed, function() GameTooltip:SetHyperlink(("item:%d:0:0:0:0:0:%d:0:60"):format(entry, seed)) end)
        end
        wait(0.05)
    end
end

-- What this test and the gear test leave behind fills the bags of the test character
local function Clean(mine)
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            local id = GetContainerItemID(bag, slot)
            if id and ((id >= 300000 and id < 306000) or mine[id]) then
                Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot))
                wait(0.15)
            end
        end
    end
    wait(0.5)
end

local script = coroutine.create(function()
    wait(4)
    GM(".gm on")
    local mine = {}
    for _, set in ipairs(SLOTS) do for _, entry in ipairs(set[2]) do mine[entry] = true end end
    for _, set in ipairs(SLOTS) do
        Clean(mine)
        for _, entry in ipairs(set[2]) do if GetInventoryItemID("player", set[1]) ~= entry then GM(".additem " .. entry, 0.3) end end
        wait(1)
        for _, worn in ipairs(set[2]) do
            Secure(("EquipItemByName(%d, %d)"):format(worn, set[1]))
            wait(0.5)
            if StaticPopup1:IsShown() then StaticPopup1Button1:Click() wait(0.4) end
            wait(0.4)
            if GetInventoryItemID("player", set[1]) == worn then
                for _, entry in ipairs(set[2]) do
                    local bag, slot = Find(entry)
                    if entry ~= worn and bag then
                        local link = GetContainerItemLink(bag, slot)
                        Look(entry, "bag", function() GameTooltip:SetBagItem(bag, slot) end)
                        Look(entry, "link", function() GameTooltip:SetHyperlink(link:match("|H(.-)|h")) end)
                        -- what addons get
                        local delta = GetItemStatDelta(link, GetInventoryItemLink("player", set[1]))
                        Check(type(delta) == "table", "GetItemStatDelta answers")
                    elseif entry ~= worn then
                        Check(false, "not in the bags: " .. entry)
                    end
                end
                if worn == set[2][1] then Links(set[1]) end
            else
                Check(false, "cannot wear " .. worn)
            end
        end
    end
    GM(".gm off")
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
MadosSelfTestScenario = { {"wait", 230}, {"quit"} }
