-- Eternity check: no spell the character knows is on hold at login ("Spell is not ready yet"), and the ones that
-- were (stances, blessings, group buffs) really cast. The 3.3.5 client puts a learned spell with AttributesExB
-- 0x8100 on hold for good (build_data.ATTR_EXB_ON_HOLD). Run it as a warrior, a paladin and a priest.
-- Lines start with "HOLD|"; PASS and FAIL lines are the verdicts. Needs GM access and MadosQASecure.
local function L(s) table.insert(MadosSelfTestLog, "HOLD|" .. (tostring(s):gsub("[\r\n]", " "))) end
local function Verdict(ok, label, detail) L((ok and "PASS|" or "FAIL|") .. label .. "|" .. tostring(detail or "")) end
local function Sleep(t) coroutine.yield(t) end
local function Cmd(s)
    if UnitIsDeadOrGhost("player") then SendChatMessage(s, "WHISPER", nil, UnitName("player")) else SendChatMessage(s, "SAY") end
end
seterrorhandler(function(msg) L("LUAERR|" .. tostring(msg)) end)

local errors = {}
local watch = CreateFrame("Frame")
watch:RegisterEvent("UI_ERROR_MESSAGE")
watch:SetScript("OnEvent", function(_, _, text) table.insert(errors, tostring(text)) end)

local function Until(check, limit)
    local stop = GetTime() + limit
    while not check() and GetTime() < stop do Sleep(0.1) end
    return check()
end
local function Cast(id)
    local name, rank = GetSpellInfo(id)
    local full = (rank and rank ~= "") and (name .. "(" .. rank .. ")") or name
    errors = {}
    MadosQASecure(string.format("CastSpellByName(%q, 'player')", full))
    return name, full
end
local function Buff(name)
    for i = 1, 40 do
        local n = UnitBuff("player", i)
        if not n then return end
        if n == name then return true end
    end
end
local function CastBuff(id)
    local name = GetSpellInfo(id)
    if Buff(name) then MadosQASecure(string.format("CancelUnitBuff('player', %q)", name)) Sleep(1) end
    local _, full = Cast(id)
    Verdict(Until(function() return Buff(name) end, 4), full .. " cast on self", table.concat(errors, "; "))
    Sleep(1.6)
end

local function Book()
    local total, held = 0, {}
    for tab = 1, GetNumSpellTabs() do
        local _, _, offset, count = GetSpellTabInfo(tab)
        for slot = offset + 1, offset + count do
            total = total + 1
            local start, duration = GetSpellCooldown(slot, BOOKTYPE_SPELL)
            if start and start > 0 then
                local name, rank = GetSpellName(slot, BOOKTYPE_SPELL)
                table.insert(held, tostring(name) .. " " .. tostring(rank) .. " " .. tostring(duration))
            end
        end
    end
    Verdict(#held == 0, "nothing in the spellbook on hold", #held .. " of " .. total .. ": " .. table.concat(held, ", "))
end

local function Stances()
    for _, id in ipairs({ 71, 2458, 2457, 71 }) do
        local name = Cast(id)
        local function On()
            for i = 1, GetNumShapeshiftForms() do
                local _, form, active = GetShapeshiftFormInfo(i)
                if form == name and active then return true end
            end
        end
        Verdict(Until(On, 4), "changed to " .. name, table.concat(errors, "; "))
        Sleep(1.6)
    end
end

local function Main()
    local class = select(2, UnitClass("player"))
    L(string.format("WHO|%s|%s|%s|%d", GetRealmName(), UnitName("player"), class, UnitLevel("player")))
    if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
    Book()
    if class == "WARRIOR" then
        Stances()
    elseif class == "PALADIN" then
        CastBuff(19740) CastBuff(20217)
    elseif class == "PRIEST" then
        for _, id in ipairs({ 21564, 27681 }) do Cmd(".learn " .. id) Sleep(1) end
        Cmd(".additem 17029 5") Sleep(2)
        local before = GetItemCount(17029)
        Cmd(".modify mana 9000") Sleep(1)          -- each prayer takes most of the bar, and a login keeps what was left
        CastBuff(21564)
        Verdict(GetItemCount(17029) == before - 1, "one candle used", before .. " -> " .. GetItemCount(17029))
        Cmd(".modify mana 9000") Sleep(1)
        CastBuff(27681) CastBuff(588)
    end
    Sleep(0.5)
    Screenshot()
    Sleep(2)
    L("DONE")
end

local co, due = nil, 0
local pump = CreateFrame("Frame")
function SpellHoldStart()
    co = coroutine.create(Main)
    pump:SetScript("OnUpdate", function()
        if GetTime() < due then return end
        local ok, wait = coroutine.resume(co)
        if not ok then L("LUAERR|driver: " .. tostring(wait)) end
        if not ok or coroutine.status(co) == "dead" then
            pump:SetScript("OnUpdate", nil)
            ForceQuit()
            return
        end
        due = GetTime() + (wait or 0)
    end)
end

MadosSelfTestScenario = { { "wait", 12 }, { "run", "SpellHoldStart()" } }
