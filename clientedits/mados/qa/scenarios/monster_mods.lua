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
    GM(".npc add temp loot " .. entry, 0.5)      -- without "loot" it is gone the moment it dies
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
-- Dead by exactly the health it has left: more would throw the body away (DeathThrow). The client lets go of a target that
-- dies, so it is taken back to look at it.
local function Kill()
    GM(".damage " .. math.max(1, UnitHealth("target")), 0.6)
    if not UnitExists("target") then Secure("TargetLastTarget()") wait(0.2) end
    return UnitExists("target") and UnitIsDead("target")
end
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

local tests, robbed = {}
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
    Secure("TargetUnit('player')")            -- the command gives it to the target
    wait(0.2)
    GM(".aura 1459")
    GM(".aura 1126")
    local function Buffs() local n = 0 for i = 1, 40 do local _, _, _, _, kind = UnitBuff("player", i) if kind == "Magic" then n = n + 1 end end return n end
    local before = Buffs()
    Secure("TargetNearestEnemy()")
    wait(0.3)
    GM(".gm off")
    GM(".damage 5")
    local gone = Until(15, function() return Buffs() < before end)
    Check(before == 2 and gone, ("Purifying: %d magic buffs, then %d"):format(before, Buffs()))
    Log("    dispels in the combat log: " .. Fought("DISPEL", "it"))
end
function tests.explosive()
    if not Start(BEAST, 1, "explosive") then return end
    local before = UnitHealth("player")
    Check(Kill(), "Explosive: it is dead")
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
        local dead = Kill()
        Secure('InteractUnit("target")')
        wait(0.8)
        Check(dead and GetNumLootItems() == 0, "Splitting: a small one leaves nothing, " .. GetNumLootItems() .. " items")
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
        for _, one in ipairs(heard) do x, y = one.text:match("Position: (%-?[%d%.]+) (%-?[%d%.]+)") if x then break end end
        if x then
            x, y = tonumber(x), tonumber(y)
            if where and math.sqrt((x - where[1]) ^ 2 + (y - where[2]) ^ 2) > 3 then jumps = jumps + 1 end
            where = { x, y }
        end
    end
    Check(jumps >= 1, "Jittery: jumped " .. jumps .. " times")
end
function tests.copycat()
    -- Fireball, Frostbolt, Fire Blast. Wrath, Smite and Lightning Bolt have scripts of their own here and are never copied.
    local copied, spells = {}, { 133, 116, 2136 }
    for _, spell in ipairs(spells) do GM(".learn " .. spell, 0.3) end
    if not Start(BEAST, 2, "copycat giant") then return end
    for _, spell in ipairs(spells) do
        fight = {}
        for _ = 1, 3 do GM((".cast %d triggered"):format(spell), 0.9) end
        local hits = Fought("SPELL_DAMAGE", me)
        Until(4, function() return Fought("SPELL_", "it", GetSpellInfo(spell)) > 0 end)
        local count, last = Fought("SPELL_DAMAGE", "it", GetSpellInfo(spell))
        Log(("    %s: %d hits, copied %d times for %s"):format(GetSpellInfo(spell), hits, count, tostring(last and last.a)))
        if count > 0 then table.insert(copied, (GetSpellInfo(spell))) end
        wait(8)                                 -- it copies every eight seconds
    end
    Check(#copied == 3, "Copycat: copied " .. table.concat(copied, ", "))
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
-- It takes the weapon itself: the hand is empty until the monster is dead, also after the fight.
local function Hand() return GetInventoryItemLink("player", 16) end
local function Carried(link)
    local count = 0
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do if GetContainerItemLink(bag, slot) == link then count = count + 1 end end end
    return count
end
local function Wear(link)
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do
        if GetContainerItemLink(bag, slot) == link then Secure(("PickupContainerItem(%d, %d) PickupInventoryItem(16)"):format(bag, slot)) wait(1) return end
    end end
end
-- A weapon of my own: free ones of the field kit (92000 to 93999) are not stolen, and other tests leave them here.
local function Arm()
    local id = GetInventoryItemID("player", 16)
    if id and (id < 92000 or id > 93999) then return end
    GM(".additem 1194", 1)                          -- Bastard Sword
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do
        if GetContainerItemID(bag, slot) == 1194 then Wear(GetContainerItemLink(bag, slot)) return end
    end end
end
local function Robbed(mods)
    GM(".gm on", 0.3)
    GM(".combatstop", 0.3)
    Arm()
    if not Start(KNIGHT, 1, mods or "borrowing") then return end
    local mine = Hand()
    if not mine then Check(false, "Borrowing: I have a weapon to begin with") return end
    if not Until(22, function() return not Hand() end) then Check(false, "Borrowing: it steals the weapon") return end
    wait(0.5)
    return mine
end
-- The letters in the box, and the weapon out of them.
local function Post(link, take)
    GM(".mailbox", 1)
    CheckInbox()
    wait(1.5)
    local found = 0
    for i = GetInboxNumItems(), 1, -1 do
        local _, _, sender, subject = GetInboxHeaderInfo(i)
        if subject == "Your stolen weapon" and GetInboxItemLink(i, 1) == link then
            found = found + 1
            Log(("    a letter from %s with %s"):format(tostring(sender), link:gsub("|", "!")))
            if take then TakeInboxItem(i, 1) wait(1) end
        end
    end
    CloseMail()
    return found
end
function tests.borrowing()
    local mine = Robbed()
    if not mine then return end
    Check(Carried(mine) == 0, "Borrowing: the hand is empty, and it is not in the bags")
    local disarmed = false
    for i = 1, 40 do if UnitDebuff("player", i) == "Disarm" then disarmed = true end end
    Check(not disarmed, "Borrowing: I may draw another weapon")
    Check(Heard("CHAT_MSG_MONSTER_SAY") ~= nil, "Borrowing: it is happy about it")
    local told = false
    for _, one in ipairs(heard) do if one.text:find("has stolen your") then told = true end end
    Check(told, "Borrowing: I am told")
    Shot("borrowing")
    -- the fight ends, and it keeps the weapon
    GM(".gm on", 0.3)
    GM(".combatstop", 0.2)
    wait(12)
    Check(not Hand() and Carried(mine) == 0, "Borrowing: it keeps the weapon after the fight")
    Secure("TargetNearestEnemy()")
    wait(0.3)
    Shot("borrowing, after the fight")
    GM(".gm off", 0.3)
    Check(Kill(), "Borrowing: it is dead")
    wait(0.5)
    Check(Hand() == mine and Carried(mine) == 0, "Borrowing: its death puts the weapon back in my hand")
    Shot("borrowing, given back")
end
function tests.borrowing_bags()
    local mine = Robbed()
    if not mine then return end
    GM(".additem 2488", 1)                          -- Gladius, white
    local _, other = GetItemInfo(2488)
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do local link = GetContainerItemLink(bag, slot) if link and link:find("item:2488:") then other = link end end end
    Until(12, function() Wear(other) return Hand() == other end)     -- it may stun me now and then
    Check(Hand() == other, "Borrowing: I drew another weapon in the fight")
    wait(1)
    Check(Kill(), "Borrowing: it is dead again")
    wait(0.5)
    Check(Hand() == other and Carried(mine) == 1, "Borrowing: the hand is full, so it is in the bags, once")
    GM(".combatstop", 1)
    Wear(mine)
    Check(Hand() == mine, "Borrowing: and can be worn again")
    GM(".additem 2488 -1", 0.5)
end
function tests.borrowing_gone()
    local mine = Robbed()
    if not mine then return end
    GM(".npc delete", 1.5)
    Check(not Hand() and Carried(mine) == 0, "Borrowing: the monster vanished, the hand is still empty")
    Check(Post(mine, true) == 1, "Borrowing: one letter with the weapon")
    Check(Carried(mine) == 1, "Borrowing: taken out of it, once")
    GM(".combatstop", 1)
    Wear(mine)
    Check(Hand() == mine, "Borrowing: and worn again")
end
-- The last one: I log out, the realm stops with the monster still holding it. monster_mods_after.lua looks in the mail.
function tests.borrowing_restart()
    local mine = Robbed()
    robbed = mine ~= nil
    if mine then Log("LEFT WITH IT " .. mine:gsub("|", "!")) end
end
function tests.after_restart()
    local id = GetInventoryItemID("player", 16)     -- the field kit fills an empty hand at the login
    Check(OLD_LETTER or not id or (id >= 92000 and id <= 93999), "Borrowing: after the restart the hand is empty, or holds a free weapon")
    GM(".mailbox", 1)
    CheckInbox()
    wait(1.5)
    local link
    for i = 1, GetInboxNumItems() do local _, _, _, subject = GetInboxHeaderInfo(i) if subject == "Your stolen weapon" then link = link or GetInboxItemLink(i, 1) end end
    CloseMail()
    Check(link ~= nil, "Borrowing: after the restart it is in the mail: " .. tostring(link and link:gsub("|", "!")))
    if not link then return end
    Check(Post(link, true) == 1 and Carried(link) == 1, "Borrowing: once")
    GM(".combatstop", 0.3)
    Wear(link)
    Check(Hand() == link, "Borrowing: and in my hand again")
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
    Check(Kill(), "Cowardice: and can be killed")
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

local order = { "names", "pounding", "purifying", "explosive", "splitting", "popular", "jittery", "copycat", "mirrored", "cowardice", "cowardice_stopped", "feast",
    "borrowing", "borrowing_bags", "borrowing_gone", "borrowing_restart" }
local script = coroutine.create(function()
    wait(4)
    Secure("CameraZoomOut(9)")
    wait(1)
    for _, name in ipairs(MONSTER_MODS_ONLY or order) do
        tests[name]()
        wait(0.3)
    end
    if not robbed then Clear() end                  -- a deleted monster sends the weapon home: this one is to be found by the restart
    for _, spell in ipairs({ 133, 116, 2136 }) do GM(".unlearn " .. spell, 0.2) end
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
