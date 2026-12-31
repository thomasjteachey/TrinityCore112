-- What is left of a corrupted and a mirrored piece after a save and a new login (wildforge_ember_after.lua). Taken from wildforge_bench.lua:
-- the Wildforge window and Path of Exile's twelve orbs on the private test realm (tools/tanaris/realm/rts-qa.ps1): needs what
-- wildforge_orbs.lua needs, and Centurion.RolledGear.Orb.Drop = 100. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'.
-- Checks: opening it from the bags, every orb used in it on gear in the bags and worn, that the realm refuses what the window
-- refuses, corrupted and mirrored pieces, and that creatures drop orbs. wildforge_ember_after.lua goes on with the same
-- character (the notes are for it, so they say EMBER).
local FOUND = { transmutation = 305907, augmentation = 305908, alteration = 305909, alchemy = 305910, chance = 305911, regal = 305912,
    chaos = 305913, exalted = 305914, annulment = 305915, scouring = 305916, vaal = 305917, mirror = 305918 }
local ORDER = { "transmutation", "augmentation", "alteration", "alchemy", "chance", "regal", "chaos", "exalted", "annulment", "scouring", "vaal", "mirror" }
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f BENCH %s"):format(GetTime(), text)) end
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

local W
local function Entry(link) return tonumber(link:match("item:(%d+)")) end
local function Name(link) return link:match("%[(.-)%]") end
local function Bag(bag, slot) return ("{ GetParent = function() return { GetID = function() return %d end } end, GetID = function() return %d end }"):format(bag, slot) end
local function RightClick(bag, slot) Secure(('ContainerFrameItemButton_OnClick(%s, "RightButton")'):format(Bag(bag, slot))) end
local function ClickOrb(id) Secure(('for _, b in ipairs(CenturionWildforgeFrame.orbs) do if b.id == %d then b:Click() end end'):format(id)) end
local function Orb(id) for _, b in ipairs(W.orbs) do if b.id == id then return b end end end
local function Choose(bag, slot)
    for i, cell in ipairs(W.cells) do
        if cell:IsShown() and cell.piece.bag == bag and cell.piece.slot == slot then
            Secure(("CenturionWildforgeFrame.cells[%d]:Click()"):format(i))
            wait(0.3)
            return true
        end
    end
end
local function Link(bag, slot) if bag then return GetContainerItemLink(bag, slot) end return GetInventoryItemLink("player", slot) end
local function Tip(bag, slot) return Lines(function(tip) if bag then tip:SetBagItem(bag, slot) else tip:SetInventoryItem("player", slot) end end) end
local function State(bag, slot)
    local all = { CenturionWildforge_Read(bag, slot) }
    local out = { rarity = all[1], level = all[2], lock = all[3], prefixes = 0, suffixes = 0, mods = {} }
    for i = 4, 99, 3 do
        if all[i + 1] == nil then break end
        local side = all[i] and "prefixes" or "suffixes"
        out[side] = out[side] + 1
        out.mods[side .. all[i + 1] .. all[i + 2]] = true
    end
    out.count = out.prefixes + out.suffixes
    return out
end
local function Kept(less, more) for key in pairs(less.mods) do if not more.mods[key] then return false end end return true end

-- The window says of the chosen piece what its tooltip and the client's functions say
local function Agrees(bag, slot, label)
    local link, state = Link(bag, slot), State(bag, slot)
    local rows = 0
    for _, side in ipairs({ W.prefixes, W.suffixes }) do
        for _, row in ipairs(side) do if row:IsShown() and row.name:GetText() ~= "empty" then rows = rows + 1 end end
    end
    Check(W.name:GetText() == Name(link) and rows == state.count, label .. ": the window shows " .. tostring(W.name:GetText()) .. " with " .. rows .. " modifiers")
    local tip = Tip(bag, slot)
    local said = false
    for _, line in ipairs(tip) do said = said or line == "Corrupted" or line == "Mirrored" end
    Check(tip[1] == Name(link) and said == (state.lock ~= nil), label .. ": so does its tooltip")
    GameTooltip:Hide()
end

-- An orb used in the window on the chosen piece
local function Use(orb, bag, slot, popup)
    local id = FOUND[orb] or orb
    local link, old, count = Link(bag, slot), State(bag, slot), GetItemCount(id)
    local label = orb .. " on " .. Name(link)
    if not Check(not Orb(id).why, label .. ": the window lets it: " .. tostring(Orb(id).why)) then return end
    heard, errors = {}, {}
    ClickOrb(id)
    if popup then
        wait(0.4)
        if not Check(StaticPopup1:IsShown() and StaticPopup1.which == "CENTURION_WILDFORGE" and GetItemCount(id) == count, label .. ": asked first") then return end
        Shot("asked " .. orb)
        Secure("StaticPopup1Button1:Click()")
    end
    Check(not SpellIsTargeting(), label .. ": nothing is left on the cursor")
    local till, cast = GetTime() + 6, false
    while GetTime() < till and (GetItemCount(id) == count or W.bar:IsShown()) do
        cast = cast or W.bar:IsShown()
        wait(0.1)
    end
    wait(0.8)
    local said
    for _, text in ipairs(heard) do if text:find(Name(link), 1, true) then said = text end end
    Check(cast and GetItemCount(id) == count - 1 and said ~= nil, label .. ": one orb used, the bar was there, the realm says what it did: " .. tostring(errors[1]))
    Agrees(bag, slot, label)
    Log("    " .. tostring(W.result:GetText()):gsub("|", "!"))
    return old, State(bag, slot), link
end

-- What the window refuses the realm refuses too, with the same words: the orb used on the piece past the window
local function Refused(orb, bag, slot)
    local id = FOUND[orb] or orb
    local why = CenturionWildforge_Why(bag, slot, id)
    local link, count = Link(bag, slot), GetItemCount(id)
    if not Check(why ~= nil, orb .. " refused on " .. Name(link) .. ": " .. tostring(why)) then return end
    errors = {}
    ClickOrb(id)
    wait(0.2)
    Check(W.result:GetText() == why and not SpellIsTargeting(), "    the window says so")
    Secure(('UseItemByName("%s")'):format(GetItemInfo(id)))
    wait(0.3)
    Secure(bag and ("UseContainerItem(%d, %d)"):format(bag, slot) or ("UseInventoryItem(%d)"):format(slot))
    wait(1)
    if SpellIsTargeting() then Secure("SpellStopTargeting()") end
    Check(GetItemCount(id) == count and Link(bag, slot) == link and (id == 305900 or errors[1] == why), "    and so does the realm: " .. tostring(errors[1]))
    wait(2.2)                                       -- the client says the same thing about a spell only once in 3 seconds
end

local function Totals(label)
    local sum = {}
    for at = 1, 18 do
        if CenturionWildforge_Read(nil, at) then
            for key, value in pairs(Sum(Tip(nil, at))) do
                if not key:find("Armor") and not key:find("Damage$") or key:find("Spell Damage") then sum[key] = (sum[key] or 0) + value end
            end
        end
    end
    GameTooltip:Hide()
    GM(".rolled totals", 0.8)
    table.remove(heard, 1)
    Check(Same(sum, Sum(heard)), label .. ": the server counts what the tooltips say")
end

local function Script()
    wait(4)
    GM(".revive", 1)                                -- a test before this one may have died
    Clean()
    GM(".gm on")
    for _, item in ipairs({ "305910 3", "305917 3", "305918 1", "302460", "304360" }) do GM(".additem " .. item, 0.6) end
    wait(1)
    Secure("CenturionWildforge_Open()")
    wait(0.5)
    W = CenturionWildforgeFrame
    local bag, slot = Find(302460)
    Choose(bag, slot)
    Use("alchemy", bag, slot)
    Use("mirror", bag, slot, true)
    local copyBag, copySlot = Find(302462, { [bag * 100 + slot] = true })
    Secure(("PickupContainerItem(%d, %d) AutoEquipCursorItem()"):format(copyBag, copySlot))
    wait(1.2)
    Secure("EquipItemByName(304360)")
    wait(1.2)
    Choose(nil, 16)
    Use("alchemy", nil, 16)
    Log("saved before") GM(".save", 6)
    Use("vaal", nil, 16, true)
    Log("saved after") GM(".save", 6)
    for _, at in ipairs({ 1, 16 }) do
        table.insert(MadosSelfTestLog, ("%.2f EMBER KEEP %d %s %s"):format(GetTime(), at, (GetInventoryItemLink("player", at) or ""):match("item:[%d:%-]+") or "none", State(nil, at).lock or ""))
    end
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
MadosSelfTestScenario = { {"wait", 480}, {"quit"} }
