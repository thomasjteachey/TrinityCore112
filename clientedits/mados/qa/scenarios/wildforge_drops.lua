-- Creatures drop Path of Exile's orbs: one from each here, on the private test realm with Centurion.RolledGear.Orb.Drop = 100 and
-- gear from every creature. The rest is wildforge_bench.lua's. -Map 1 -Place '7766.5,-4100.8,697.6,2.66'.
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

local function Entry(link) return tonumber(link:match("item:(%d+)")) end
local function Name(link) return link:match("%[(.-)%]") end

local function Script()
    wait(4)
    GM(".revive", 1)
    Clean()
    GM(".gm on")
    -- They drop
    local seen, kinds = 0, {}
    for n = 1, 8 do
        GM(".npc add 7432", 1.2)          -- no summon: those drop nothing of ours
        Secure('TargetUnit("Frostsaber Stalker") if not UnitExists("target") then TargetNearestEnemy() end')
        wait(0.4)
        local function Near()
            GM(".npc info", 0.5)
            for _, text in ipairs(heard) do
                local x, y, z = text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+)")
                if x then GM((".go xyz %s %s %.1f 1"):format(x, y, z:gsub("%.$", "") + 0.5), 0.8) break end
            end
        end
        Near()
        GM(".gm off", 0.3)
        for _ = 1, 10 do                            -- without a target .damage hits whoever says it
            if UnitExists("target") and UnitCanAttack("player", "target") and not UnitIsDead("target") then break end
            Secure("TargetNearestEnemy()")
            wait(0.3)
        end
        if UnitExists("target") and UnitCanAttack("player", "target") then GM(".damage " .. UnitHealth("target"), 0.7) end
        for try = 1, 6 do
            if not UnitExists("target") then Secure("TargetLastTarget()") end
            errors = {}
            Secure('InteractUnit("target")')
            wait(0.8)
            if GetNumLootItems() > 0 then break end
            if errors[1] and errors[1]:find("too far", 1, true) then Near() end
        end
        local orbs = 0
        for at = 1, GetNumLootItems() do
            local loot = GetLootSlotLink(at)
            local id = loot and Entry(loot) or 0
            if id >= 305907 and id <= 305918 then orbs = orbs + 1 kinds[Name(loot)] = (kinds[Name(loot)] or 0) + 1 end
            if id >= 305901 and id <= 305906 then Check(false, "a quest's orb dropped") end
        end
        Check(orbs == 1, "creature " .. n .. ": " .. orbs .. " orb, " .. GetNumLootItems() .. " things in all")
        seen = seen + orbs
        if n == 1 then Shot("loot") end
        CloseLoot()
        Secure("TargetLastTarget()")
        GM(".npc delete", 0.4)
        GM(".gm on", 0.3)
    end
    for name, count in pairs(kinds) do Log("    dropped: " .. name .. " " .. count) end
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
