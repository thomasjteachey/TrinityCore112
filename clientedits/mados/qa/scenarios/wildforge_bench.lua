-- The Wildforge window and Path of Exile's twelve orbs on the private test realm (tools/tanaris/realm/rts-qa.ps1): needs what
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
    local mine = {}
    for bag = 1, 4 do                               -- others test with this character too: bags of our own, gone again at the end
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
    for _, key in ipairs(ORDER) do GM(".additem " .. FOUND[key] .. " 10", 0.4) end
    GM(".additem 305900 2", 0.4)
    GM(".additem 302460", 0.8)
    wait(1)
    for _, key in ipairs(ORDER) do
        local bag, slot = Find(FOUND[key])
        if not Check(bag ~= nil, "got orbs: " .. key) then return end
        local all = table.concat(Tip(bag, slot), "\n")
        Log("    " .. all:gsub("\n", " / "))
        Check(all:find("Use: ", 1, true) and all:find("Wildforged item", 1, true) and all:find("Right Click to Open the Wildforge", 1, true) and not all:find("Binds", 1, true),
            key .. ": says what it does, does not bind")
        Check(select(8, GetItemInfo(FOUND[key])) == (key == "mirror" and 10 or 20) and GetItemIcon(FOUND[key]) ~= nil, key .. ": stacks, has a picture: " .. tostring(GetItemIcon(FOUND[key])))
    end
    GameTooltip:Hide()

    -- Opened from the bags
    Check(issecurevariable("ContainerFrameItemButton_OnClick"), "a click in the bags is still the client's own")
    Secure("OpenAllBags()")
    wait(0.5)
    RightClick(Find(FOUND.chaos))
    wait(0.5)
    W = CenturionWildforgeFrame
    if not Check(W and W:IsShown() and not SpellIsTargeting(), "a right click on an orb opens the window") then return end
    Shot("opened")
    local bag, slot = Find(302460)
    RightClick(bag, slot)
    wait(0.4)
    Check(Link(bag, slot) and W.name:GetText() == Name(Link(bag, slot)), "a right click on a piece puts it in, and does not wear it")
    Agrees(bag, slot, "white")
    Shot("white")
    Secure("CloseAllBags()")

    -- One piece through all of them
    for _, key in ipairs({ "augmentation", "alteration", "regal", "chaos", "exalted", "annulment", "scouring", "vaal", "mirror", 305900 }) do Refused(key, bag, slot) end
    local old, new = Use("transmutation", bag, slot)
    if not old then return end
    Check(new.rarity == 1 and new.count > 0, "transmutation: green, " .. new.count .. " modifiers")
    Shot("green")
    for _, key in ipairs({ "transmutation", "alchemy", "chance", "chaos", "exalted" }) do Refused(key, bag, slot) end
    old, new = Use("alteration", bag, slot)
    Check(new.rarity == 1 and not (Kept(old, new) and Kept(new, old)), "alteration: green, others")
    if new.count == 2 then
        Refused("augmentation", bag, slot)
        old, new = Use("annulment", bag, slot)
        Check(new.count == 1 and Kept(new, old), "annulment: one less, the other stays")
    end
    Refused("annulment", bag, slot)
    old, new = Use("augmentation", bag, slot)
    Check(new.rarity == 1 and new.count == 2 and Kept(old, new), "augmentation: one more, the other stays")
    old, new = Use("regal", bag, slot)
    Check(new.rarity == 2 and new.count == 3 and Kept(old, new), "regal: blue, one more, the others stay")
    Refused("regal", bag, slot)
    old, new = Use("exalted", bag, slot)
    Check(new.rarity == 2 and new.count == 4 and Kept(old, new), "exalted: one more, the others stay")
    Shot("full")
    Refused("exalted", bag, slot)
    old, new = Use("chaos", bag, slot)
    Check(new.rarity == 2 and not (Kept(old, new) and Kept(new, old)), "chaos: blue, others")
    old, new = Use(305900, bag, slot)
    Check(new.rarity == 2 and new.count == old.count, "the ember works in the window")
    old, new = Use("scouring", bag, slot)
    Check(new.rarity == 0 and new.count == 0, "scouring: white")
    old, new = Use("alchemy", bag, slot)
    Check(new.rarity == 2 and new.count >= 3, "alchemy: blue, " .. new.count .. " modifiers")
    old, new = Use("mirror", bag, slot, true)
    Check(new.lock == nil and Kept(old, new), "mirror: the piece is as it was")
    local link = Link(bag, slot)
    local copyBag, copySlot = Find(Entry(link), { [bag * 100 + slot] = true })
    if Check(copyBag ~= nil, "mirror: there are two") then
        Check(Link(copyBag, copySlot) == link and State(copyBag, copySlot).lock == "Mirrored", "mirror: the same, and mirrored")
        Choose(copyBag, copySlot)
        Agrees(copyBag, copySlot, "the copy")
        Shot("mirrored")
        for _, key in ipairs({ "chaos", "mirror", "vaal", 305900 }) do Refused(key, copyBag, copySlot) end
    end
    Choose(bag, slot)
    Use("scouring", bag, slot)
    old, new = Use("chance", bag, slot)
    Check(new.rarity >= 1 and new.count > 0, "chance: rarity " .. new.rarity)

    -- Worn: up in rarity, and corrupted
    Secure(("PickupContainerItem(%d, %d) AutoEquipCursorItem()"):format(copyBag, copySlot))
    wait(1.2)
    Totals("the copy worn")
    GM(".additem 304360", 0.8)
    Secure("EquipItemByName(304360)")
    wait(1.2)
    if Check(Choose(nil, 16), "worn gear can be chosen") then
        Use("alchemy", nil, 16)
        Totals("alchemy on the worn axe")
        old, new = Use("chaos", nil, 16)
        Totals("chaos on the worn axe")
        old, new = Use("vaal", nil, 16, true)
        Check(new.lock == "Corrupted" and new.rarity - old.rarity <= 1 and new.count - old.count <= 1, "vaal: corrupted, rarity " .. old.rarity .. " to " .. new.rarity)
        Totals("vaal on the worn axe")
        Shot("corrupted")
        for _, key in ipairs({ "chaos", "scouring", 305900 }) do Refused(key, nil, 16) end
    end
    for _, at in ipairs({ 1, 16 }) do
        table.insert(MadosSelfTestLog, ("%.2f EMBER KEEP %d %s %s"):format(GetTime(), at, (GetInventoryItemLink("player", at) or ""):match("item:[%d:%-]+") or "none", State(nil, at).lock or ""))
    end

    -- Stopped half way: the orb stays, and the window goes on
    local count = GetItemCount(FOUND.scouring)
    Choose(bag, slot)
    ClickOrb(FOUND.scouring)
    if StaticPopup1:IsShown() then wait(0.3) Secure("StaticPopup1Button1:Click()") end
    wait(0.7)
    Secure("SpellStopCasting()")
    wait(1)
    Check(GetItemCount(FOUND.scouring) == count and not W.bar:IsShown(), "stopped: no orb used: " .. tostring(W.result:GetText()))
    Use("scouring", bag, slot, State(bag, slot).rarity >= 3)
    Secure("CenturionWildforgeFrame:Hide()")

    -- They drop
    local seen = 0
    for n = 1, 6 do
        GM(".npc add 7432", 1.2)
        Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
        wait(0.4)
        GM(".gm off", 0.3)
        if not UnitExists("target") then Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end') wait(0.4) end
        GM(".damage " .. UnitHealth("target"), 0.6)     -- first: then it no longer walks
        GM(".npc info", 0.5)
        for _, text in ipairs(heard) do
            local x, y, z = text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
            if x then GM((".go xyz %s %s %.1f 1"):format(x, y, z:gsub("%.$", "") + 0.5), 0.8) break end
        end
        for _ = 1, 5 do
            if not UnitExists("target") then Secure("TargetLastTarget()") end
            Secure('InteractUnit("target")')
            wait(0.8)
            if GetNumLootItems() > 0 then break end
        end
        local orbs = 0
        for at = 1, GetNumLootItems() do
            local loot = GetLootSlotLink(at)
            local id = loot and Entry(loot) or 0
            if id >= 305907 and id <= 305918 then orbs = orbs + 1 Log("    dropped " .. Name(loot)) end
            if id >= 305901 and id <= 305906 then Check(false, "a quest's orb dropped") end
        end
        seen = seen + orbs
        if n == 1 then Shot("loot") end
        CloseLoot()
        Secure("TargetLastTarget()")
        GM(".npc delete", 0.4)
        GM(".gm on", 0.3)
    end
    Check(seen == 6, "six creatures, " .. seen .. " orbs")

    for at = 0, 4 do                                -- all but what is worn, for the test after this one
        for n = 1, GetContainerNumSlots(at) do
            local id = GetContainerItemID(at, n)
            if id and id >= 300000 and id < 306000 then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(at, n)) wait(0.2) end
        end
    end
    for _, at in ipairs(mine) do
        Secure(("PickupInventoryItem(%d) DeleteCursorItem()"):format(ContainerIDToInventoryID(at)))
        wait(0.6)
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
MadosSelfTestScenario = { {"wait", 480}, {"quit"} }
