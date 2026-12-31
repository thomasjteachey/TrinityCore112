-- After wildforge_ember.lua, with the same character: what was rerolled is still what it was after a new login, counts, and a
-- world bot given gear and embers wears the one, uses the other, and shows it all when inspected (all 32 bits go through that packet).
local EMBER = 305900
local BOT = "Corbrith"         -- a level 60 character of the realm's bot accounts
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
local function Counts(unit, label)
    local sum, worn = {}, 0
    for at = 1, 18 do
        local link = GetInventoryItemLink(unit, at)
        local entry = link and tonumber(link:match("item:(%d+)"))
        if entry and entry >= 300000 and entry < 305200 then
            worn = worn + 1
            local lines = Lines(function(tip) tip:SetInventoryItem(unit, at) end)
            Log(("    %s wears %s"):format(label, link:gsub("|", "!")))
            Check(link:find("[" .. lines[1] .. "]", 1, true) ~= nil, label .. ": tooltip and link name it alike")
            for key, value in pairs(Sum(lines)) do
                if not key:find("Armor") and not key:find("Damage$") or key:find("Spell Damage") then sum[key] = (sum[key] or 0) + value end
            end
        end
    end
    GM(".rolled totals", 0.8)
    table.remove(heard, 1)
    Check(worn > 0 and Same(sum, Sum(heard)), label .. ": the server counts what the tooltips say")
end

local function Script()
    wait(4)
    local kept, locks = {}, {}
    for _, line in ipairs(MadosSelfTestLog) do
        local at, item, lock = line:match("EMBER KEEP (%d+) (%S+) ?(%a*)")
        if at then kept[tonumber(at)], locks[tonumber(at)] = item, lock end
    end
    Check(kept[1] and kept[16], "the run before left its notes")
    for at, item in pairs(kept) do
        local link = GetInventoryItemLink("player", at)
        Check(link and link:match("item:[%d:%-]+") == item, "slot " .. at .. " is what it was before the login: " .. item)
        Check((select(3, CenturionWildforge_Read(nil, at)) or "") == locks[at], "    and as locked as it was: " .. locks[at])
    end
    Secure("ClearTarget()")
    Counts("player", "I")

    GM(".gm on")
    GM(".playerbot pve summon " .. BOT, 5)
    local bot
    for _ = 1, 120 do                               -- it finishes what it does first
        Secure(('TargetUnit("%s")'):format(BOT))
        wait(1)
        if (UnitName("target") or ""):find("^" .. BOT) and CheckInteractDistance("target", 1) then bot = BOT break end   -- a surname may follow
    end
    if not Check(bot ~= nil, "a bot came: " .. tostring(bot)) then return end
    for _, entry in ipairs({ 303464, 303363, 303264 }) do GM(".additem " .. entry, 0.8) end       -- ring, necklace, cloak: anybody wears them
    for _ = 1, 4 do GM(".additem 305900 20", 0.8) end
    local big
    for _ = 1, 14 do                                -- it looks at its bags every 15 seconds
        wait(6)
        Secure('NotifyInspect("target")')
        wait(1.5)
        for at = 1, 18 do
            local link = GetInventoryItemLink("target", at)
            local entry, seed = tonumber(link and link:match("item:(%d+)") or 0), link and Seed(link)
            if entry >= 300000 and entry < 305200 and seed and (seed < 0 or seed > 65535) then big = link end
        end
        if big then break end
    end
    if not Check(big ~= nil, "the bot wears Wildforged gear and has rerolled it: " .. tostring(big):gsub("|", "!")) then return end
    -- it may reroll again between the look and the count
    for try = 1, 3 do
        Secure('NotifyInspect("target")')
        wait(1)
        local link = {}
        for at = 1, 18 do link[at] = GetInventoryItemLink("target", at) or "" end
        Secure('NotifyInspect("target")')
        wait(1)
        local same = true
        for at = 1, 18 do if link[at] ~= (GetInventoryItemLink("target", at) or "") then same = false end end
        if same then break end
    end
    Counts("target", "the bot")
    Shot("inspected")
    GameTooltip:Hide()
    GM(".playerbot pve dismiss", 1)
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
MadosSelfTestScenario = { {"wait", 400}, {"quit"} }
