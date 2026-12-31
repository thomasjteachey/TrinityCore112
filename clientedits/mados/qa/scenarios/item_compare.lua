-- The stat changes under the equipped item, for random ("of the Eagle"), Wildforged and ordinary gear, on the private test
-- realm (tools/tanaris/realm/rts-qa.ps1 -Pack rolled.MPQ). Every item of a slot is worn in turn and the others are looked at,
-- in the bag and through their link: the changes shown must be what the two items' own tooltips say.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f COMPARE %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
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
    { "^Equip: .* critical strike by ([%d%.]+)%%", "melee and ranged " .. CRIT },
    { "^Equip: .* chance to hit by ([%d%.]+)%%", "chance to hit%" },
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
local function Read(lines, last)
    local sum = {}
    for i = 1, last do
        for _, rule in ipairs(SAID) do
            local number, rest = lines[i]:match(rule[1])
            if number then
                local key = rule[2] or (rest .. (rule[1]:find("%%%%") and "%" or ""))
                Put(sum, key, tonumber(number) * (rule[3] or 1))
                break
            end
        end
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
    wait(0.05)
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

local script = coroutine.create(function()
    wait(4)
    GM(".gm on")
    for _, set in ipairs(SLOTS) do
        for _, entry in ipairs(set[2]) do if not Find(entry) then GM(".additem " .. entry) end end
    end
    wait(2)
    for _, set in ipairs(SLOTS) do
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
                        Log("not in the bags: " .. entry)
                    end
                end
            else
                Log("cannot wear " .. worn)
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
