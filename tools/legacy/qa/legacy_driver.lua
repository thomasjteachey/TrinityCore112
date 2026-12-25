-- Legacy system: the self-test that drives it from a real client.
-- A scenario for the Mados self-test harness (centurion/eternity/tools/run_eternity_qa.ps1 on Eternity).
-- Needs a GM account (it types GM commands) and the QA client's MadosQASecure for protected calls.
--
-- The pass depends on who logs in:
--   A  a level 60 priest of an account with no trades learnt yet: earns challenges the natural way, spends and
--      resets points, tries every refusal, and checks all nineteen perks (outside, in a dungeon, in a battleground).
--   B  any other class of the same account: must know the first character's challenges and points at login.
--   R  LEGACY_QA_PARTS "rewards": the four rewards of the track, from the quest to the rifle, the cub and the mount.
--   H  a Hardcore character that leads a guild: the death facts and the guild hand-over.
-- Every line starts with "LEGQA|"; PASS and FAIL lines are the verdicts.

local WO, BH, CHEF, BART, LURE, STUDY = 110290, 110291, 110289, 110286, 110293, 110284
local REST, THRILL, ALERT, TALENTED, MEDIC, FLIER = 110301, 110296, 110305, 110298, 110303, 110300
local FOOD, QUICK, REINF, HONOR, PERM, DIPLO, REAG = 110313, 110315, 110318, 110319, 110316, 110314, 110309
local PLACEHOLDER, BONUS = 113508, 110292
LEGACY_QA_PARTS = LEGACY_QA_PARTS or "professions fishing cooking adventure resourcefulness candle"   -- pass A: which trees to check
local TREES = 3
local LOOT = 1505                                   -- gameobject loot of an iron deposit (Bountiful Harvest)
local HARDCORE_GUILD = "Legacy Watch"               -- pass H: its guild
local HARDCORE_HEIR = "Madosqaa"                   -- pass H: a member of the Hardcore character's guild

-- the server knows a character by its first name; UnitName adds the surname where a realm has them
local function FirstName() return (UnitName("player"):match("^%S+")) end
local function L(s) table.insert(MadosSelfTestLog, "LEGQA|" .. (tostring(s):gsub("[\r\n]", " "))) end
local function Sleep(t) coroutine.yield(t) end
local function Secure(code) if MadosQASecure then MadosQASecure(code) else RunScript(code) end end
-- the client sends no /say while dead; the server reads commands out of any chat type
local function Cmd(s)
    if UnitIsDeadOrGhost("player") then SendChatMessage(s, "WHISPER", nil, FirstName()) else SendChatMessage(s, "SAY") end
end
local function Verdict(ok, label, detail) L((ok and "PASS|" or "FAIL|") .. label .. "|" .. tostring(detail or "")) end

seterrorhandler(function(msg) L("LUAERR|" .. tostring(msg)) end)

local got, hard, measured = {}, {}, {}
local watch = CreateFrame("Frame")
watch:RegisterEvent("CHAT_MSG_ADDON")
watch:RegisterEvent("CHAT_MSG_SYSTEM")
watch:RegisterEvent("UI_ERROR_MESSAGE")
watch:SetScript("OnEvent", function(self, event, a1, a2)
    if event == "CHAT_MSG_ADDON" then
        if a1 ~= "CCGAME" or type(a2) ~= "string" then return end
        if #a1 + 1 + #a2 > 255 then L("FAIL|a message over 255 bytes|" .. #a2) end
        if a2:sub(1, 7) == "LEGACY:" then table.insert(got, a2:sub(8))
        elseif a2:sub(1, 9) == "HARDCORE:" then table.insert(hard, a2:sub(10)) L("RXH|" .. a2:sub(10)) end
    elseif event == "CHAT_MSG_SYSTEM" then
        local perk, rest = tostring(a1):match("^LM (%d+) (.*)$")
        if perk then
            local value = rest:match(": (.*)$")
            measured[tonumber(perk)] = measured[tonumber(perk)] or {}
            table.insert(measured[tonumber(perk)], value)
        end
        L("SYS|" .. tostring(a1):gsub("|", "/"))
    else
        L("UIERR|" .. tostring(a1))
    end
end)

-- ------------------------------------------------------------------ talking to the server

-- The last complete state block and the counts of the last definitions block.
local state, defs = {}, {}
local twin = {}   -- challenge -> true when it is the Hardcore twin
local function Read()
    for _, line in ipairs(got) do
        local kind, rest = line:match("^(%S+) ?(.*)$")
        if kind == "DEFS" then
            defs = { NODE = 0, ENTRY = 0, EDGE = 0, TREE = 0, CHAL = 0, TRWD = 0 }
        elseif kind == "CHAL" then
            for id, rules in rest:gmatch("(%d+):%d+:(%d)") do defs.CHAL = defs.CHAL + 1 twin[tonumber(id)] = rules == "1" end
        elseif defs[kind] then
            defs[kind] = defs[kind] + 1
        elseif kind == "DEFSEND" then
            defs.ends = rest
        elseif kind == "STATE" then
            local e, a, c, s, lv = rest:match("^(%d+) (%d+) (%d+) (%d+) (%d+)")
            state = { earned = tonumber(e), available = tonumber(a), cap = tonumber(c), spent = tonumber(s), level = tonumber(lv),
                ranks = {}, challenge = {}, reagent = {} }
        elseif kind == "RANKS" then
            for node, rank in rest:gmatch("(%d+):(%d+)") do state.ranks[tonumber(node)] = tonumber(rank) end
        elseif kind == "EARNED" then
            for id, date, mine, who in rest:gmatch("(%d+):(%d+):(%d):([^,]+)") do
                state.challenge[tonumber(id)] = { mine = mine == "1", who = who }
            end
        elseif kind == "NOREAGENT" then
            for id in rest:gmatch("%d+") do state.reagent[tonumber(id)] = true end
        end
    end
end
local function Find(text)
    for _, line in ipairs(got) do if line:sub(1, #text) == text then return line end end
end
-- Waits only as long as it takes: until check() holds, at most `limit` seconds.
local function Until(check, limit)
    local stop = GetTime() + limit
    while not check() and GetTime() < stop do Sleep(0.1) end
    return check()
end
local function Req(request)
    got = {}
    SendAddonMessage("CCGAMEREQ", "LEGACY:" .. request, "WHISPER", FirstName())
    Until(function()
        local result = Find("RESULT ")
        if Find("OFF") then return true end
        if result and result:match("^RESULT SET [1-9]") then return true end
        return got[#got] == "STATEEND"
    end, 4)
    Read()
end
local function Hard(request)
    hard = {}
    SendAddonMessage("CCGAMEREQ", "HARDCORE:" .. request, "WHISPER", FirstName())
    Until(function() return hard[1] end, 3)
    return hard[#hard]
end
local function Build(pairs_)
    local items = {}
    for i = 1, #pairs_, 2 do table.insert(items, pairs_[i] .. "=" .. pairs_[i + 1]) end
    return table.concat(items, ",")
end
local function Refused(label, code, pairs_)
    local before = state.spent
    Req("SET " .. Build(pairs_))
    Verdict(Find("RESULT SET " .. code), label, got[1])
    Req("STATE")
    Verdict(state.spent == before, label .. ": nothing spent", state.spent)
end
local function SetBuild(label, pairs_)
    Req("RESET 0")
    Verdict(Find("RESULT RESET 0") and state.spent == 0, "reset before " .. label, state.spent)
    local total = 0
    for i = 2, #pairs_, 2 do total = total + pairs_[i] end
    Req("SET " .. Build(pairs_))
    Verdict(Find("RESULT SET 0"), "build " .. label .. " accepted", got[1])
    Verdict(state.spent == total and state.available == math.min(state.earned, state.cap) - total, "points after " .. label,
        tostring(state.spent) .. " spent, " .. tostring(state.available) .. " left")
end
local function Measure(loot)
    measured = {}
    Cmd(".legacy measure" .. (loot and (" " .. loot) or ""))
    Until(function() return measured[19] end, 5)
end
local function Is(where, perk, want)
    local value = measured[perk] and measured[perk][1]
    Verdict(value == want, "perk " .. perk .. " " .. where, tostring(value) .. " (want " .. want .. ")")
end
local function Near(where, perk, low, high)
    local value = tonumber(measured[perk] and measured[perk][1])
    Verdict(value and value >= low and value <= high, "perk " .. perk .. " " .. where, tostring(value) .. " (want " .. low .. ".." .. high .. ")")
end

-- ------------------------------------------------------------------ things in the world

local function AuraLeft(name)
    for _, filter in ipairs({ "HELPFUL", "HARMFUL" }) do
        for i = 1, 40 do
            local aura, _, _, _, _, duration = UnitAura("player", i, filter)
            if not aura then break end
            if aura == name then return duration end
        end
    end
end
local function CastSelf(spell, wait)
    Secure('TargetUnit("player")')
    Cmd(".cast self " .. spell .. " triggered")
    Sleep(wait or 1.5)
end
local entered = 0
local world = CreateFrame("Frame")
world:RegisterEvent("PLAYER_ENTERING_WORLD")
world:SetScript("OnEvent", function() entered = entered + 1 end)
local function Go(where)
    local before = entered
    Cmd(".go xyz " .. where)
    Until(function() return entered > before end, 4)      -- no loading screen on the same map
    Sleep(entered > before and 2.5 or 1)
end
local HOME = "-13207 275 21.9 0"
local STOCKADE = "54.23 0.28 -18.34 34"

-- ------------------------------------------------------------------ pass A

local function EarnChallenges()
    Req("SYNC")
    local counts = string.format("%d %d %d %d %d %d", defs.TREE or 0, defs.NODE or 0, defs.ENTRY or 0, defs.EDGE or 0, defs.CHAL or 0, defs.TRWD or 0)
    Verdict(defs.ends == counts and defs.TREE == TREES, "definitions are complete", counts .. " / " .. tostring(defs.ends))
    Verdict(defs.CHAL == 96, "96 challenges", defs.CHAL)
    Verdict(state.cap == 16, "point cap", state.cap)
    local mine = state.challenge
    Verdict(mine[62000] and mine[62001] and mine[62002], "class challenges earned by level at login", state.earned)
    Verdict(not mine[63999] and not mine[61499], "no other class's challenge", "")

    got = {}
    local before = state.earned
    Cmd(".setskill 171 149 150") Sleep(1.5) Req("STATE")
    Verdict(state.earned == before, "149 skill earns nothing", state.earned)
    got = {}
    Cmd(".setskill 171 150 150") Sleep(1.5) Read()
    Verdict(Find("EARN 62012 "), "150 alchemy earns its challenge at once", Find("EARN"))
    Verdict(state.earned == before + 1, "and one point", state.earned)
    Cmd(".setskill 171 300 300") Sleep(1.5)
    for _, skill in ipairs({ 164, 333, 202, 165 }) do Cmd(".setskill " .. skill .. " 300 300") Sleep(1.2) end
    Cmd(".modify reputation 889 42000") Sleep(1.5) Cmd(".modify reputation 890 42000") Sleep(1.5)
    Req("STATE")
    Verdict(state.challenge[62023] and state.challenge[62019], "every step of a trade at 300", "")
    Verdict(state.challenge[62048], "battleground reputation challenge", "")
    Verdict(state.earned >= 16, "enough points for the rest of the test", state.earned)
    Verdict(state.level == state.earned, "track level follows the points", state.level)
    Verdict(state.available == 16, "never more than the cap to spend", state.available)
end

local function Refusals()
    Req("RESET 0")
    Refused("placeholder node", 6, { PLACEHOLDER, 1 })
    Refused("Forever-only perk", 6, { BONUS, 1 })
    Refused("unknown node", 2, { 5, 1 })
    Refused("rank too high", 2, { WO, 6 })
    Refused("gate not met", 4, { WO, 4, CHEF, 1 })
    Refused("required node not maxed", 5, { REST, 4, THRILL, 5, TALENTED, 1 })
    Refused("over the cap", 3, { WO, 5, BH, 5, REST, 5, THRILL, 2 })
    Req("SET nonsense")
    Verdict(Find("RESULT SET 2"), "malformed request", got[1])
    Req("RESET 7")
    Verdict(Find("RESULT RESET 2"), "reset of an unknown tree", got[1])
    Req("CLAIM 1")
    Verdict(Find("RESULT CLAIM 9"), "claim on an empty track", got[1])

    SetBuild("two trees", { WO, 5, CHEF, 2, REST, 5 })
    Refused("refund that hollows a gate", 4, { WO, 4 })
    Req("RESET 1187")
    Verdict(state.spent == 5 and state.ranks[REST] == 5, "one tree reset leaves the other", state.spent)
end

local function Baseline()
    Req("RESET 0")
    Measure(LOOT)
    Is("without the perk", 1, "500") Is("without the perk", 3, "0") Is("without the perk", 4, "10000")
    Is("without the perk", 7, "1.00 1.00") Is("without the perk", 11, "60000") Is("without the perk", 12, "1000 1.00")
    Is("without the perk", 13, "60000") Is("without the perk", 15, "0.1000") Is("without the perk", 17, "60000")
    Is("without the perk", 19, "none") Is("without the perk", 6, "0") Is("without the perk", 9, "0")
    Is("without the perk", 10, "4:0 5:0 6:0 7:0 8:0 9:0 10:1 30:21 59:50 60:51 ")
end

local function Professions()
    SetBuild("professions", { WO, 5, BH, 5, BART, 2, LURE, 2, STUDY, 1, CHEF, 1 })
    Measure(LOOT)
    Is("rank 5", 1, "600") Is("rank 2", 4, "9000") Near("rank 1", 3, 850, 1150)
    for _, text in ipairs(measured[2] or {}) do L("HARVEST|" .. text) end

    -- Dedicated Study, cast by the client's own spell when it knows it, by the server otherwise
    Cmd(".setskill 171 280 300") Sleep(1) Cmd(".setskill 164 290 300") Sleep(1)
    Cmd(".setskill 185 295 300") Sleep(1)
    local function Skill(name)
        for i = 1, GetNumSkillLines() do
            local line, header, _, rank = GetSkillLineInfo(i)
            if not header and line == name then return rank end
        end
    end
    Secure('CastSpellByID(96110)') Sleep(2.5)
    Verdict(Skill("Alchemy") == 281, "Dedicated Study raises the lowest trade by one", Skill("Alchemy"))
    Secure('CastSpellByID(96110)') Sleep(2)
    Verdict(Skill("Alchemy") == 281, "and only once in 23 hours", Skill("Alchemy"))

    SetBuild("vendor", { WO, 5, BART, 2 })
    -- a vendor: the shown price is the paid price
    Cmd(".npc add temp 1257") Sleep(2.5)                  -- a trade goods vendor
    Secure('TargetUnit("Keldric Boucher")') Sleep(0.5) Secure('InteractUnit("target")') Sleep(2)
    if GetMerchantNumItems() > 0 then
        local name, _, price = GetMerchantItemInfo(1)
        local link = GetMerchantItemLink(1)
        Cmd(".modify money 100000") Sleep(1.5)
        local money = GetMoney()
        BuyMerchantItem(1, 1) Sleep(2)
        Verdict(money - GetMoney() == price, "vendor takes the price it shows", tostring(name) .. " " .. price .. " / " .. (money - GetMoney()))
        L("VENDOR|" .. tostring(link) .. "|" .. tostring(price))
    else
        L("FAIL|no vendor window|" .. tostring(UnitName("target")))
    end
    CloseMerchant()
    if UnitName("target") == "Keldric Boucher" then Cmd(".npc delete") Sleep(1) end
end

local function Fishing()
    SetBuild("fishing", { WO, 5, BH, 5, LURE, 2 })
    Cmd(".learn 7620") Cmd(".learn 7738") Sleep(1) Cmd(".setskill 356 300 300") Sleep(1)
    Measure()
    Is("no lure", 5, "0")
    Cmd(".additem 6256") Cmd(".additem 6529 2") Sleep(2.5)
    Secure('EquipItemByName("Fishing Pole")') Sleep(2)
    Secure('UseItemByName("Shiny Bauble")') Sleep(0.5) Secure('PickupInventoryItem(16)') Sleep(6)
    Secure('ClearCursor()')
    Measure()
    Near("rank 2 with a lure", 5, 4700, 5300)
end

local function Cooking()
    SetBuild("cooking", { WO, 5, CHEF, 5, BART, 2 })
    Measure()
    Near("rank 5", 3, 4700, 5300)
    Cmd(".additem 2679 -200") Sleep(1.5)
    local before = GetItemCount(2679)
    Cmd(".gobject add temp 29784 60") Sleep(1.5)            -- a campfire
    Secure('TargetUnit("player")')
    for _ = 1, 40 do Cmd(".cast self 2538 triggered") Sleep(0.35) end
    Sleep(2)
    local made = GetItemCount(2679) - before
    Verdict(made > 46 and made < 76, "40 cooked meals at 50%", made)
end

-- Reagent Economy, by the client's own cast: spell, reagent. Runs for any class listed here.
local REAGENT_SPELLS = {
    PRIEST = { { 27681, 17029 }, { 21564, 17029 } },
    DRUID = { { 21850, 17026 } },
}
local function Candle()
    local spells = REAGENT_SPELLS[select(2, UnitClass("player"))] or {}
    local function Try(label, spell, reagent)
        local name = GetSpellInfo(spell)
        Cmd(".unaura " .. spell) Cmd(".modify mana 20000") Sleep(1.5)
        local start, length = GetSpellCooldown(name)
        L(string.format("COOLDOWN|%s|%s|%s %s|now %.3f", name, label, tostring(start), tostring(length), GetTime()))
        Secure('TargetUnit("player")') Secure("CastSpellByID(" .. spell .. ")") Sleep(2.5)
        local left = AuraLeft(name)
        L("CAST|" .. name .. "|" .. label .. "|reagents " .. GetItemCount(reagent) .. "|" .. tostring(left))
        return left
    end
    for _, item in ipairs(spells) do
        local spell, reagent = item[1], item[2]
        local name = GetSpellInfo(spell)
        Req("RESET 0")
        Cmd(".additem " .. reagent .. " -40") Sleep(1.5)
        Verdict(Try("not owned, no reagent", spell, reagent) == nil, name .. ": without the perk the reagent is needed", "")
        SetBuild("candle", { FOOD, 3, QUICK, 2, REINF, 5, PERM, 2, REAG, 1 })
        Verdict(state.reagent[spell], name .. " is in the no-reagent list", "") Sleep(1.5)
        local left = Try("owned, no reagent", spell, reagent)
        Verdict(left, name .. ": cast without the reagent", left)
    end
end

local function Adventure()
    SetBuild("adventure", { REST, 5, THRILL, 5, ALERT, 2, MEDIC, 2, FLIER, 1 })
    Measure()
    Is("rank 5", 7, "1.20 1.20") Is("rank 5", 8, "5") Is("rank 2", 9, "10") Is("rank 2", 11, "50000") Is("rank 1", 12, "500 1.20")
    CastSelf(11196)
    Verdict(AuraLeft("Recently Bandaged") == 50, "Recently Bandaged lasts 50 s", AuraLeft("Recently Bandaged"))
    Cmd(".unaura 11196") Sleep(1)

    Cmd(".npc add temp 7461") Sleep(2.5)                   -- a level 58 hostile
    Secure('TargetNearestEnemy()') Sleep(1)
    L("TARGET|" .. tostring(UnitName("target")) .. "|" .. tostring(UnitLevel("target")))
    Cmd(".die") Sleep(2)
    Verdict(AuraLeft("Thrill of Adventure") == 10, "a worthy kill starts the heal", AuraLeft("Thrill of Adventure"))
    Secure('ClearTarget()')

    -- inside a dungeon
    Go(STOCKADE)
    Measure()
    Is("in a dungeon", 11, "60000") Is("in a dungeon", 9, "10") Is("in a dungeon", 7, "1.20 1.20")
    CastSelf(11196)
    Verdict(AuraLeft("Recently Bandaged") == 60, "Recently Bandaged keeps 60 s in a dungeon", AuraLeft("Recently Bandaged"))
    Cmd(".unaura 11196") Sleep(1)
    Cmd(".npc add temp 7461") Sleep(2.5)
    Secure('TargetNearestEnemy()') Sleep(1)
    Cmd(".die") Sleep(2)
    Verdict(AuraLeft("Thrill of Adventure") == nil, "no heal from a kill in a dungeon", AuraLeft("Thrill of Adventure"))
    Secure('ClearTarget()')

    -- a battleground (".debug bg" has to be on)
    Go(HOME)
    Cmd(".debug bg") Sleep(1)
    for i = 1, GetNumBattlegroundTypes() do
        if GetBattlegroundInfo(i) == "Warsong Gulch" then RequestBattlegroundInstanceInfo(i) end
    end
    Sleep(3) JoinBattlefield(0)
    for _ = 1, 40 do
        for i = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(i) == "confirm" then Secure("AcceptBattlefieldPort(" .. i .. ", 1)") end
        end
        Sleep(1.5)
        if select(2, IsInInstance()) == "pvp" then break end
    end
    Sleep(3)
    Verdict(select(2, IsInInstance()) == "pvp", "in a battleground", GetRealZoneText())
    Measure()
    Is("in a battleground", 9, "0") Is("in a battleground", 11, "60000")
    CastSelf(11196)
    Verdict(AuraLeft("Recently Bandaged") == 60, "Recently Bandaged keeps 60 s in a battleground", AuraLeft("Recently Bandaged"))
    local before = entered
    LeaveBattlefield()
    Until(function() return entered > before end, 20) Sleep(2.5)
    Measure()
    Is("back outside", 9, "10")
    Cmd(".debug bg") Sleep(1)

    -- a flight: Stormwind to Sentinel Hill
    Cmd(".modify money 100000") Cmd(".cheat taxi on")
    Go("-8840.56 489.7 109.6 0")
    Secure('TargetUnit("Dungar Longdrink")') Sleep(0.5) Secure('InteractUnit("target")') Sleep(2)
    if GossipFrame:IsShown() then SelectGossipOption(1) Sleep(2) end
    if NumTaxiNodes() > 0 then
        for i = 1, NumTaxiNodes() do
            if TaxiNodeName(i):find("Sentinel Hill") then
                local full, money = TaxiNodeCost(i), GetMoney()
                TakeTaxiNode(i) Sleep(5)
                Verdict(UnitOnTaxi("player"), "in flight", "")
                Verdict(math.abs((money - GetMoney()) - full / 2) <= 1, "half fare", full .. " shown, " .. (money - GetMoney()) .. " paid")
                L("SPEED|" .. tostring(GetUnitSpeed("player")) .. "|32 is stock")
                break
            end
        end
    else
        L("FAIL|no taxi map|" .. tostring(UnitName("target")))
    end
    Cmd(".cheat taxi off")
    Go(HOME)

    SetBuild("talented", { REST, 5, TALENTED, 5 })
    Measure()
    Is("rank 5", 10, "4:0 5:1 6:2 7:3 8:4 9:5 10:6 30:26 59:51 60:51 ")
end

local function Resourcefulness()
    SetBuild("resourcefulness", { FOOD, 3, QUICK, 2, REINF, 5, PERM, 2, REAG, 1 })
    Measure()
    Is("rank 3", 13, "120000") Is("rank 5", 15, "0.0600") Is("rank 2", 17, "120000")
    CastSelf(19705) L("FOODBUFF|" .. tostring((AuraLeft("Well Fed"))))
    CastSelf(18194) Verdict(AuraLeft("Mana Regeneration") == 1200, "Nightfin Soup's buff lasts 20 min", AuraLeft("Mana Regeneration"))
    CastSelf(21562) Verdict(AuraLeft("Prayer of Fortitude") == 7200, "Prayer of Fortitude lasts 2 h", AuraLeft("Prayer of Fortitude"))
    CastSelf(1243) L("SINGLE|" .. tostring((AuraLeft("Power Word: Fortitude"))) .. "|3600 is stock: single buffs are not lengthened")

    -- death, ghost, resurrection
    Secure('TargetUnit("player")') Cmd(".die") Sleep(3)
    RepopMe() Sleep(12)
    L("GHOST|" .. tostring(UnitIsGhost("player")) .. "|speed " .. tostring(GetUnitSpeed("player")))
    Cmd(".list auras") Sleep(1.5)
    Cmd(".revive") Sleep(3)
    Verdict(AuraLeft("The Quick and the Dead") == 120, "free helpful spells for 2 min after a resurrection", AuraLeft("The Quick and the Dead"))
    local heal, smite = select(4, GetSpellInfo(2061)), select(4, GetSpellInfo(585))
    L("COST|flash heal " .. tostring(heal) .. "|smite " .. tostring(smite))
    local mana = UnitPower("player", 0)
    Secure('CastSpellByID(2061)') Sleep(2.2)
    Verdict(UnitPower("player", 0) >= mana, "a heal costs nothing", mana .. " -> " .. UnitPower("player", 0))
    Cmd(".npc add temp 7461") Sleep(2.5) Secure('TargetNearestEnemy()') Sleep(0.5)
    mana = UnitPower("player", 0)
    Secure('CastSpellByID(585)') Sleep(3)
    Verdict(UnitPower("player", 0) < mana, "a harmful spell still costs mana", mana .. " -> " .. UnitPower("player", 0))
    Verdict(AuraLeft("The Quick and the Dead") == nil, "combat ends the free spells", AuraLeft("The Quick and the Dead"))
    Req("SET " .. FOOD .. "=0")
    Verdict(Find("RESULT SET 8"), "no changes in combat", got[1])
    Cmd(".die") Sleep(3) Secure('ClearTarget()') Cmd(".combatstop") Sleep(3)

    SetBuild("honor", { FOOD, 3, QUICK, 2, HONOR, 5, DIPLO, 5 })
    Measure()
    Is("rank 5", 16, "1.10") Is("rank 5", 18, "10")
    local function Honor() return GetHonorCurrency() end
    local before = Honor()
    Secure('TargetUnit("player")') Cmd(".honor add 1000") Sleep(2)
    L("HONOR|1000 granted gave " .. tostring(Honor() - before))
end

local function PassA()
    L("PASS-NAME|A")
    local first = not state.challenge[62023]
    if first then
        EarnChallenges()
        Refusals()
        Baseline()
    end
    for name, part in pairs({ professions = Professions, fishing = Fishing, cooking = Cooking,
        adventure = Adventure, resourcefulness = Resourcefulness, candle = Candle }) do
        if LEGACY_QA_PARTS:find(name) then
            local began = GetTime()
            part()
            L(string.format("TIME|%s|%.0f s", name, GetTime() - began))
        end
    end
    Req("RESET 0")
    Verdict(state.spent == 0 and state.available == 16, "everything handed back", state.available)
    Measure()
    Is("after the last reset", 16, "1.00") Is("after the last reset", 18, "0") Is("after the last reset", 9, "0")
end

-- ------------------------------------------------------------------ pass B

local function PassB()
    L("PASS-NAME|B")
    local alch, own = state.challenge[62012], 0
    Verdict(alch and not alch.mine, "the other character's challenge is known, not as mine", alch and alch.who)
    for _, c in pairs(state.challenge) do if c.mine then own = own + 1 end end
    Verdict(own == 3, "this character's own class challenges are mine", own)
    Verdict(state.earned >= 20, "points of both characters", state.earned)
    Verdict(state.spent == 0, "nothing spent on this character", state.spent)
    SetBuild("on the second character", { WO, 5, CHEF, 5 })
    Req("RESET 0")
end

-- ------------------------------------------------------------------ pass H

local function PassH()
    L("PASS-NAME|H")
    Req("SYNC")
    local right, wrong = 0, 0
    for id, c in pairs(state.challenge) do
        if c.mine then if twin[id] then right = right + 1 else wrong = wrong + 1 end end
    end
    Verdict(right > 0 and wrong == 0, "a Hardcore character earns the Hardcore twins only", right .. " twins, " .. wrong .. " normal")
    if not IsInGuild() then   -- the pass makes its own guild; the clean-up deletes it
        Secure('TargetUnit("player")')
        Cmd('.guild create "' .. HARDCORE_GUILD .. '"')
        Until(IsInGuild, 5)
        Cmd('.guild invite ' .. HARDCORE_HEIR .. ' "' .. HARDCORE_GUILD .. '"') Sleep(1.5)
    end
    local first = Hard("STATE")
    Verdict(first and first:match("^STATE 1 0 1 0 0 1 %d+$"), "a living Hardcore guild master", first)
    Verdict(Hard("MEMBER nobodyatall") == "MEMBER nobodyatall 0", "a stranger is no member", hard[#hard])
    Verdict(Hard("MEMBER " .. HARDCORE_HEIR) == "MEMBER " .. HARDCORE_HEIR .. " 1", "a member is found", hard[#hard])
    Verdict(Hard("SETLEADER " .. HARDCORE_HEIR) == "SETLEADER 5 " .. HARDCORE_HEIR, "a living master has to use the guild command", hard[#hard])
    hard = {}
    Secure('TargetUnit("player")') Cmd(".die") Sleep(3)
    Verdict(hard[1] and hard[1]:match("^STATE 1 1 1 0 0 1 "), "the death sends the rule", hard[1])
    hard = {}
    SendAddonMessage("CCGAMEREQ", "HARDCORE:SETLEADER " .. HARDCORE_HEIR, "WHISPER", FirstName()) Sleep(2.5)
    Verdict(hard[1] == "SETLEADER 0 " .. HARDCORE_HEIR, "the dead master hands over", hard[1])
    Verdict(hard[2] and hard[2]:match("^STATE 1 1 1 0 0 0 "), "and leads no more", hard[2])
end

-- ------------------------------------------------------------------ pass R: the reward track
-- LEGACY_QA_PARTS = "rewards" (or "rewards off" with the system switched off), a level 60 character of an account
-- with few points. LEGACY_QA_BOT: a playerbot to shoot at.

local WILEY = "-1048.2 -3663.2 23.9 1 4.1"
local REWARD = {   -- points, reward id, item, quest title
    { 15, 1, 96201, "Legacy Reward: Replica Ironforge Air Rifle" }, { 25, 2, 96202, "Legacy Reward: Spectral Bear Cub" },
    { 40, 3, 96203, "Legacy Reward: Spectral Bear Tabard" }, { 55, 4, 96204, "Legacy Reward: Reins of the Spectral Bear" },
}
local quest = CreateFrame("Frame")
local at = {}
for _, e in ipairs({ "GOSSIP_SHOW", "QUEST_GREETING", "QUEST_DETAIL", "QUEST_PROGRESS", "QUEST_COMPLETE", "QUEST_FINISHED" }) do quest:RegisterEvent(e) end
quest:SetScript("OnEvent", function(_, event) at[event] = true end)

local function Talk()
    at = {}
    CloseGossip() CloseQuest() Sleep(0.3)
    Secure('TargetUnit("Innkeeper Wiley")') Sleep(0.3)
    Secure('InteractUnit("target")')
    Until(function() return at.GOSSIP_SHOW or at.QUEST_GREETING or at.QUEST_DETAIL end, 4)
    Sleep(0.3)
end
-- the Legacy quests Wiley shows: title -> index
local function Offers(...)
    local list, index = {}, 0
    for i = 1, select("#", ...) do
        local text = select(i, ...)
        if type(text) == "string" then
            index = index + 1
            if text:find("^Legacy Reward") then list[text] = index list.n = (list.n or 0) + 1 end
        end
    end
    return list
end
local function Offered() Talk() return Offers(GetGossipAvailableQuests()) end
local function AddPoints(total)      -- any challenge counts; earned by command, one by one
    Secure('TargetUnit("player")')
    for id in pairs(twin) do
        if state.earned >= total then break end
        if not state.challenge[id] then Cmd(".achievement add " .. id) Sleep(0.35) state.earned = state.earned + 1 state.challenge[id] = {} end
    end
    Sleep(1) Req("STATE")
    Verdict(state.earned == total and state.level == total, total .. " points", state.earned .. ", track level " .. tostring(state.level))
end
local function Take(title)
    local list = Offered()
    if not list[title] then return false end
    SelectGossipAvailableQuest(list[title])
    if not Until(function() return at.QUEST_DETAIL end, 3) then return false end
    L("TEXT|" .. GetQuestText()) Sleep(0.3)
    if title == REWARD[1][4] then Screenshot() Sleep(0.5) end
    AcceptQuest() Sleep(1.2)
    Talk()
    local active = Offers(GetGossipActiveQuests())
    if active[title] then SelectGossipActiveQuest(active[title]) end
    Until(function() return at.QUEST_PROGRESS or at.QUEST_COMPLETE end, 3)
    if at.QUEST_PROGRESS and not at.QUEST_COMPLETE then CompleteQuest() Until(function() return at.QUEST_COMPLETE end, 3) end
    got = {}
    GetQuestReward(0)
    Until(function() return got[#got] == "STATEEND" end, 4)
    return true
end
local function Claimed()
    local line = Find("CLAIMED ")
    return line and line:sub(9) or ""
end
local function Unit(kind, name)
    for i = 1, GetNumCompanions(kind) do
        local creature, title, spell, icon = GetCompanionInfo(kind, i)
        if title == name then return i, creature, spell, icon end
    end
end
local function Shots(label, count)
    for i = 1, count or 2 do
        L("SHOT|" .. label .. " " .. i) Screenshot() Sleep(0.8)
        MoveViewRightStart(0.5) Sleep(1.1) MoveViewRightStop() Sleep(0.3)
    end
end

-- the three seconds between shots start when a shot has left the barrel
local function Fire()
    Until(function() return not UnitCastingInfo("player") and GetInventoryItemCooldown("player", 18) == 0 end, 10)
    Secure('UseInventoryItem(18)')
end
local function Rifle()
    Secure('UseItemByName("Holstered Replica Ironforge Air Rifle")')
    Until(function() return GetItemCount(96205) == 1 end, 5)
    Verdict(GetItemCount(96205) == 1, "the holster hands out a rifle", GetItemCount(96205))
    Secure('EquipItemByName("Replica Ironforge Air Rifle")') Sleep(1.5)
    Verdict(GetInventoryItemID("player", 18) == 96205, "it can be equipped", GetInventoryItemID("player", 18))
    Verdict(AuraLeft("Fair Game!"), "and makes its holder fair game", (AuraLeft("Fair Game!")))

    Fire() Sleep(3.2)
    Verdict(not AuraLeft("Air Rifle Score"), "a shot into the air scores nothing", "")
    local bot = LEGACY_QA_BOT
    if bot then
        Cmd(".playerbot pve summon " .. bot)
        Verdict(Until(function() return GetNumPartyMembers() > 0 and UnitIsConnected("party1") end, 60), "the bot has come", "")
        if GetNumPartyMembers() == 0 then return end
        Sleep(3) Cmd(".summon " .. bot) Sleep(1) Secure('TargetUnit("' .. bot .. '")') Cmd(".aura 42716") Sleep(1)      -- to right in front, rooted (a GM freeze is immune to the stun)
        Cmd(".gps") Sleep(0.5) Secure('TargetUnit("' .. bot .. '")') Sleep(0.5) Cmd(".gps") Cmd(".distance") Sleep(0.5)
        L("BOT|" .. tostring(UnitName("target")) .. "|" .. tostring(CheckInteractDistance("target", 3)))
        Fire() Sleep(3.2)
        Verdict(not AuraLeft("Air Rifle Score"), "someone without a rifle is not hit", "")
        Secure('TargetUnit("' .. bot .. '")') Cmd(".aura 96143") Sleep(1)
        Fire()
        local stunned
        Until(function()
            for i = 1, 16 do
                local name, _, _, _, _, duration = UnitDebuff("target", i)
                if name == "BB Shot" then stunned = duration end
            end
            return stunned
        end, 5)
        Shots("shootout", 1)
        Verdict(stunned == 2.5, "one with a rifle is stunned", tostring(stunned) .. " s")
        Verdict(AuraLeft("Air Rifle Score"), "and it counts", "")
        Cmd(".unaura 42716") Sleep(0.5)
        Secure('TargetUnit("' .. bot .. '")') Cmd(".playerbot pve dismiss") Sleep(1)
    else
        Secure('TargetUnit("player")') Cmd(".aura 96146") Sleep(1)
    end
    Secure('EquipItemByName(96203)') Sleep(0.5)
    PickupInventoryItem(18) PutItemInBackpack() Sleep(1.5)
    Verdict(not AuraLeft("Fair Game!") and not AuraLeft("Air Rifle Score"), "putting it away ends the game", "")
    Verdict(AuraLeft("Quitter") == 40, "and the quitter waits", tostring((AuraLeft("Quitter"))) .. " s")
    Secure('EquipItemByName("Replica Ironforge Air Rifle")') Sleep(1.5)
    got = {}
    Fire() Sleep(0.6)
    Verdict(not UnitCastingInfo("player"), "no shot while waiting", tostring((UnitCastingInfo("player"))))
end

-- what the four rewards do, once they are in the bags
local function Items()
    CloseGossip()
    Go(HOME)
    for _, item in ipairs({ 96201, 96202, 96203, 96204, 96205 }) do
        local name, _, quality, _, level, class, sub, _, slot, icon = GetItemInfo(item)
        L("ITEM|" .. table.concat({ item, tostring(name), tostring(quality), tostring(level), tostring(slot), tostring(icon) }, "|"))
    end

    Cmd(".learn 33391") Sleep(1.5)
    Secure('UseItemByName("Spectral Bear Cub")') Sleep(2.5)
    Secure('UseItemByName("Reins of the Spectral Bear")') Sleep(4.5)
    local cub, mount = Unit("CRITTER", "Spectral Bear Cub"), Unit("MOUNT", "Spectral Bear")
    Verdict(cub, "the cub is learnt", select(3, Unit("CRITTER", "Spectral Bear Cub")))
    Verdict(mount, "the mount is learnt", select(3, Unit("MOUNT", "Spectral Bear")))
    Secure('EquipItemByName("Spectral Bear Tabard")') Sleep(1.5)
    Verdict(GetInventoryItemID("player", 19) == 96203, "the tabard is worn", GetInventoryItemID("player", 19))
    SetView(2) Sleep(1.5)
    MoveViewRightStart(1) Sleep(1) MoveViewRightStop()
    Shots("tabard", 2)
    if cub then CallCompanion("CRITTER", cub) Sleep(3) Shots("cub", 2) end
    if mount then
        CallCompanion("MOUNT", mount) Sleep(4.5)
        Verdict(IsMounted(), "mounted", "")
        local speed = GetUnitSpeed and GetUnitSpeed("player")
        L("AURA|" .. tostring((AuraLeft("Spectral Bear"))) .. "|" .. tostring(speed))
        Shots("mount", 5)
        Secure('MoveForwardStart()') Sleep(0.8) L("SPEED|" .. tostring(GetUnitSpeed("player"))) Screenshot() Sleep(0.4)
        Verdict(math.abs((GetUnitSpeed("player") or 0) - 14) < 0.1, "twice as fast as on foot", GetUnitSpeed("player"))
        Secure('MoveForwardStop()') Sleep(0.5) Dismount() Sleep(1)
    end
    Go(WILEY)
    Rifle()
    Go(HOME)
end

local function PassR()
    L("PASS-NAME|R")
    Cmd(".modify speed 1") Go(WILEY)
    if LEGACY_QA_PARTS:find("off") then
        Talk()
        Verdict(at.GOSSIP_SHOW and not Offers(GetGossipAvailableQuests()).n, "system off: Wiley keeps the rewards to himself", tostring(at.GOSSIP_SHOW))
        return
    end
    if LEGACY_QA_PARTS:find("items") then      -- only what the rewards do
        for _, r in ipairs(REWARD) do Cmd(".additem " .. r[3]) Sleep(0.5) end
        return Items()
    end
    Verdict(defs.TRWD == 4, "four rewards on the track", defs.TRWD)
    for i = GetNumQuestLogEntries(), 1, -1 do      -- a borrowed bot's log may be full
        SelectQuestLogEntry(i)
        if not select(5, GetQuestLogTitle(i)) then SetAbandonQuest() AbandonQuest() Sleep(0.15) end
    end
    Sleep(1) L("LOG|" .. select(2, GetNumQuestLogEntries()) .. " quests left")
    AddPoints(14)
    Verdict(not Offered().n, "nothing at 14 points", "")
    Req("CLAIM 1") Verdict(Find("RESULT CLAIM 9 1"), "the window cannot claim before the level", got[1])
    for i, r in ipairs(REWARD) do
        if i > 1 then AddPoints(r[1] - 1) Verdict(not Offered()[r[4]], "not yet at " .. (r[1] - 1), "") end
        AddPoints(r[1])
        local list = Offered()
        Verdict(list[r[4]] and list.n == 1, "one new quest at " .. r[1], r[4])
        Req("CLAIM " .. r[2]) Verdict(Find("RESULT CLAIM 11 " .. r[2]), "the window sends you to Wiley", got[1])
        Verdict(Take(r[4]) and GetItemCount(r[3]) == 1, "reward received: " .. (GetItemInfo(r[3]) or r[3]), GetItemCount(r[3]))
        local want = {} for k = 1, i do want[k] = tostring(REWARD[k][2]) end
        Verdict(Claimed() == table.concat(want, ","), "the state says so at once", Claimed())
        Verdict(not Offered()[r[4]], "only once", "")
    end
    Items()
end

-- ------------------------------------------------------------------ start

local function Main()
    L(string.format("WHO|%s|%s|%s|%d", GetRealmName(), UnitName("player"), select(2, UnitClass("player")), UnitLevel("player")))
    L("PUSHED|" .. #got .. " Legacy and " .. #hard .. " Hardcore records arrived without asking")
    local mode = Hard("STATE")
    Req("SYNC")
    if LEGACY_QA_PARTS:find("rewards") then
        if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
        PassR()
    elseif not state.earned then
        L("FAIL|the system did not answer|" .. tostring(got[1]))
    elseif mode and mode:match("^STATE 1 ") then
        PassH()
    else
        if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
        if LEGACY_QA_PARTS == "candle" then Candle() Req("RESET 0")
        elseif select(2, UnitClass("player")) == "PRIEST" then PassA() else PassB() end
    end
    L("DONE")
end

local co, due = nil, 0
local pump = CreateFrame("Frame")
function LegacyQAStart()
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

MadosSelfTestScenario = { { "wait", 12 }, { "run", "LegacyQAStart()" } }
