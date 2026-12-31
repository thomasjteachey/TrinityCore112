-- The monster modifiers that do something of their own (RolledGear.h, MonsterMods.cpp), one after another on the private
-- test realm (tools/tanaris/realm/rts-qa.ps1): -Map 1 -Place '7766.5,-4100.8,697.6,2.66', -TimeoutSeconds 400.
-- "shot N" lines name the pictures. The character is a level 60 warrior with a weapon in its hand.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f MODS %s"):format(GetTime(), text)) end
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
    wait(0.4)
end

local heard, fight = {}, {}
local ears = CreateFrame("Frame")
for _, event in ipairs({ "CHAT_MSG_SYSTEM", "CHAT_MSG_MONSTER_SAY", "CHAT_MSG_MONSTER_EMOTE", "UI_ERROR_MESSAGE", "COMBAT_LOG_EVENT_UNFILTERED" }) do ears:RegisterEvent(event) end
ears:SetScript("OnEvent", function(_, event, ...)
    if event == "COMBAT_LOG_EVENT_UNFILTERED" then
        local _, what, _, from, _, _, to, _, id, spell, _, a, b, c = ...
        table.insert(fight, { what = what, from = from, to = to, id = id, spell = spell, a = a, b = b, c = c })
        return
    end
    local text = tostring((...))
    table.insert(heard, { event = event, text = text })
    Log(event:gsub("CHAT_MSG_", "") .. " " .. text:gsub("|", "!"))
end)
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.4) end
local function Heard(event) for _, one in ipairs(heard) do if one.event == event then return one.text end end end
local me = UnitName("player")
local function Fought(what, from, spell)
    local count, last = 0
    for _, one in ipairs(fight) do
        if one.what:find(what) and (not from or one.from == from or (from == "it" and one.from ~= me)) and (not spell or one.spell == spell) then count = count + 1 last = one end
    end
    return count, last
end
local function Until(seconds, test)
    local late = GetTime() + seconds
    repeat
        if test() then return true end
        wait(0.1)
    until GetTime() > late
    return false
end

local BEAST, KNIGHT = 7434, 1833
local place, back = "7766.5 -4100.8 697.6 1", "7763.8 -4105 699 1"      -- the monster here, me five yards behind it
local function Clear()
    GM(".gm on", 0.3)
    for _ = 1, 8 do
        Secure("TargetNearestEnemy()")
        wait(0.15)
        if not UnitExists("target") then break end
        GM(".npc delete", 0.3)
    end
    GM(".combatstop", 0.2)
end
-- A fresh one with these modifiers; the fight starts when gm mode is off and it is hurt a little.
local function Start(entry, rarity, mods, calm)
    Clear()
    if UnitIsDeadOrGhost("player") then GM(".revive", 1.5) end
    GM(".go xyz " .. place, 0.8)
    GM(".modify hp 30000", 0.3)
    GM(".npc add temp " .. entry, 0.5)
    GM(".go xyz " .. back, 1.2)
    Secure("TargetNearestEnemy()")
    wait(0.3)
    heard, fight = {}, {}
    GM((".rolled monster %d %s"):format(rarity, mods), 0.6)
    Log(("---- %s: %s, %d health"):format(mods, tostring(UnitName("target")), UnitHealthMax("target")))
    if not UnitExists("target") then Check(false, "there is a monster for " .. mods) return end
    if calm then return true end
    GM(".gm off", 0.3)
    GM(".damage 5", 0.3)
    return true
end
local function Hurt(part) GM(".damage " .. math.max(1, math.floor(UnitHealthMax("target") * part)), 0.4) end
local function Level() return UnitLevel("target") end
local function Near()
    local seen, count = {}, 0
    for _ = 1, 14 do
        Secure("TargetNearestEnemy()")
        wait(0.12)
        local guid = UnitGUID("target")
        if guid and not UnitIsDead("target") and not seen[guid] then
            seen[guid] = true
            count = count + 1
            Log(("    near: %s, level %d, %d of %d health"):format(UnitName("target"), UnitLevel("target"), UnitHealth("target"), UnitHealthMax("target")))
        end
    end
    return count, seen
end

local tests = {}
function tests.names()
    if not Start(KNIGHT, 4, "pounding feast cowardice borrowing", true) then return end
    Check(UnitName("target") == "Pounding Scarlet Knight of the Feast, Cowardice and Borrowing", "its name: " .. UnitName("target"))
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER", 0, -120)
    GameTooltip:SetUnit("target")
    for i = 1, GameTooltip:NumLines() do Log("    " .. tostring(_G["GameTooltipTextLeft" .. i]:GetText())) end
    Shot("names")
    GameTooltip:Hide()
end
function tests.pounding()
    if not Start(BEAST, 1, "pounding") then return end
    Check(Until(15, function() return IsFalling() end), "Pounding: sent flying")
    wait(0.3)
    Shot("pounding")
end
function tests.purifying()
    if not Start(BEAST, 1, "purifying", true) then return end
    GM(".aura 1459")
    GM(".aura 1126")
    local function Buffs() local n = 0 for i = 1, 40 do local _, _, _, _, kind = UnitBuff("player", i) if kind == "Magic" then n = n + 1 end end return n end
    local before = Buffs()
    GM(".gm off")
    GM(".damage 5")
    Check(before > 0 and Until(15, function() return Buffs() < before end), ("Purifying: %d magic buffs, then %d"):format(before, Buffs()))
    Log("    dispels in the combat log: " .. Fought("DISPEL", "it"))
end
function tests.explosive()
    if not Start(BEAST, 1, "explosive") then return end
    Hurt(2)
    local before = UnitHealth("player")
    Check(UnitIsDead("target"), "Explosive: it is dead")
    wait(0.8)
    Shot("explosive, before")
    local hit = Until(4, function() return Fought("SPELL_DAMAGE", "it") > 0 end)
    Shot("explosive, after")
    local _, blow = Fought("SPELL_DAMAGE", "it")
    Check(hit, ("Explosive: blew up for %s (%s), health %d to %d of %d"):format(tostring(blow and blow.a), tostring(blow and blow.spell), before, UnitHealth("player"), UnitHealthMax("player")))
    Check(Heard("CHAT_MSG_MONSTER_EMOTE") ~= nil, "Explosive: it was announced")
end
function tests.splitting()
    if not Start(BEAST, 2, "splitting giant") then return end
    Hurt(0.55)
    wait(1)
    Shot("splitting")
    local count, seen = Near()
    Check(count == 3, "Splitting: " .. count .. " of them")
    -- a small one has nothing on it
    local small
    for _ = 1, 10 do
        Secure("TargetNearestEnemy()")
        wait(0.12)
        if UnitName("target") == "Rabid Shardtooth" or UnitClassification("target") == "normal" then small = true break end
    end
    if small then
        GM(".damage 100000", 0.8)
        Secure('InteractUnit("target")')
        wait(0.8)
        Check(UnitIsDead("target") and GetNumLootItems() == 0, "Splitting: a small one leaves nothing, " .. GetNumLootItems() .. " items")
        CloseLoot()
    else Check(false, "Splitting: a small one to kill") end
end
function tests.popular()
    if not Start(KNIGHT, 1, "popular") then return end
    Hurt(0.3)
    wait(0.8)
    Shot("popular")
    Check(Near() == 3, "Popular: it and two friends")
    Check(Heard("CHAT_MSG_MONSTER_SAY") ~= nil, "Popular: it called them")
end
function tests.jittery()
    if not Start(BEAST, 1, "jittery") then return end
    local where, jumps = nil, 0
    for _ = 1, 24 do
        heard = {}
        GM(".npc info", 0.5)
        local x, y
        for _, one in ipairs(heard) do x, y = one.text:match("X: (%-?[%d%.]+) Y: (%-?[%d%.]+)") if x then break end end
        if x then
            x, y = tonumber(x), tonumber(y)
            if where and math.sqrt((x - where[1]) ^ 2 + (y - where[2]) ^ 2) > 3 then jumps = jumps + 1 end
            where = { x, y }
        end
    end
    Check(jumps >= 1, "Jittery: jumped " .. jumps .. " times")
end
function tests.copycat()
    local copied = {}
    for _, spell in ipairs({ 133, 116, 5176, 403, 585, 686 }) do GM(".learn " .. spell, 0.2) end
    if not Start(BEAST, 2, "copycat giant") then return end
    for _, spell in ipairs({ 133, 116, 5176, 403, 585, 686 }) do
        fight = {}
        for _ = 1, 3 do GM((".cast %d triggered"):format(spell), 0.9) end
        local hits = Fought("SPELL_DAMAGE", me)
        Until(4, function() return Fought("SPELL_", "it", GetSpellInfo(spell)) > 0 end)
        local count, last = Fought("SPELL_DAMAGE", "it", GetSpellInfo(spell))
        Log(("    %s: %d hits, copied %d times for %s"):format(GetSpellInfo(spell), hits, count, tostring(last and last.a)))
        if count > 0 then table.insert(copied, (GetSpellInfo(spell))) end
        wait(2.5)
    end
    Check(#copied >= 2, "Copycat: copied " .. table.concat(copied, ", "))
end
function tests.mirrored()
    if not Start(BEAST, 2, "mirrored giant") then return end
    fight = {}
    for _ = 1, 24 do GM(".cast 133 triggered", 0.25) end
    wait(1.5)
    local back = 0
    for _, one in ipairs(fight) do if one.what == "SPELL_MISSED" and one.a == "REFLECT" then back = back + 1 end end
    Check(back >= 2 and back <= 14, "Mirrored: " .. back .. " of 24 reflected")
end
function tests.borrowing()
    if not Start(KNIGHT, 1, "borrowing") then return end
    local function Disarmed() for i = 1, 40 do local name = UnitDebuff("player", i) if name == "Disarm" then return true end end end
    Check(Until(14, Disarmed), "Borrowing: disarmed")
    wait(0.8)
    Shot("borrowing")
    Check(Heard("CHAT_MSG_MONSTER_SAY") ~= nil, "Borrowing: it is happy about it")
    Check(Until(14, function() return not Disarmed() end), "Borrowing: and has the weapon back")
    wait(0.6)
    Shot("borrowing, given back")
end
function tests.borrowing_dies()
    if not Start(KNIGHT, 1, "borrowing") then return end
    local function Disarmed() for i = 1, 40 do local name = UnitDebuff("player", i) if name == "Disarm" then return true end end end
    if Until(14, Disarmed) then
        wait(0.5)
        GM(".damage 100000", 0.8)
        Check(UnitIsDead("target") and not Disarmed(), "Borrowing: its death gives the weapon back")
    else Check(false, "Borrowing: disarmed a second time") end
end
function tests.cowardice()
    if not Start(KNIGHT, 1, "cowardice") then return end
    Hurt(0.84)
    wait(0.8)
    local cast = UnitCastingInfo("target")
    local buff = UnitBuff("target", 1)
    Check(cast == "Hearthstone", "Cowardice: it casts " .. tostring(cast))
    Check(buff == "Divine Shield", "Cowardice: under " .. tostring(buff))
    Check(Heard("CHAT_MSG_MONSTER_SAY") ~= nil, "Cowardice: it says why")
    local health = UnitHealth("target")
    Shot("cowardice")
    Check(Until(12, function() return not UnitExists("target") end), "Cowardice: gone home, with " .. health .. " health")
end
function tests.cowardice_stopped()
    if not Start(KNIGHT, 1, "cowardice") then return end
    Hurt(0.84)
    Until(10, function() return not UnitBuff("target", 1) end)
    GM(".cast 853 triggered", 0.6)
    local cast = UnitCastingInfo("target")
    Check(not cast, "Cowardice: a stun stops the cast")
    wait(6)
    Check(UnitExists("target") and not UnitIsDead("target"), "Cowardice: so it is still here")
    GM(".damage 100000", 0.5)
    Check(UnitIsDead("target"), "Cowardice: and can be killed")
end
function tests.feast()
    if not Start(KNIGHT, 2, "feast savage") then return end
    Hurt(0.5)
    local level, health = Level(), UnitHealth("target")
    for _ = 1, 12 do
        if UnitIsDeadOrGhost("player") then break end
        GM(".modify hp 1", 1)
    end
    Check(UnitIsDeadOrGhost("player"), "the Feast: it killed me")
    wait(1.2)
    Secure("TargetLastTarget()")
    if not UnitExists("target") then Secure("TargetNearestEnemy()") end
    wait(0.3)
    Check(UnitExists("target") and Level() == level + 1, ("the Feast: level %d, then %d"):format(level, Level()))
    Check(UnitHealth("target") == UnitHealthMax("target"), ("the Feast: %d health, then %d of %d"):format(health, UnitHealth("target"), UnitHealthMax("target")))
    Shot("feast")
    GM(".revive", 1.5)
end

local order = { "names", "pounding", "purifying", "explosive", "splitting", "popular", "jittery", "copycat", "mirrored", "borrowing", "borrowing_dies", "cowardice", "cowardice_stopped", "feast" }
local script = coroutine.create(function()
    wait(4)
    Secure("CameraZoomOut(9)")
    wait(1)
    for _, name in ipairs(MONSTER_MODS_ONLY or order) do
        tests[name]()
        wait(0.3)
    end
    Clear()
    for _, spell in ipairs({ 133, 116, 5176, 403, 585, 686 }) do GM(".unlearn " .. spell, 0.2) end
    GM(".unaura all", 0.3)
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
MadosSelfTestScenario = { {"wait", 400}, {"quit"} }
