-- World bots leave room between fights, and bystanders keep out of them. On the private test realm, with easier_bots.sql and
-- easier_bots_drive.sh:   rts-qa.ps1 -Scenario ...\easier_bots.lua -Drive ...\easier_bots_drive.sh -Sql ...\easier_bots.sql -Map 1 -Place '7286.3,-3995,704.5,0' -TimeoutSeconds 600
-- First in Silithus among the monsters, since a bot looks after others only while it has a fight of its own; then in Winterspring, 140
-- yards from the next monster, where nothing draws the bots away.
-- War Mode off: healers beside us who help while nobody fights, then a fight with one bot, and no help for either. War Mode on, and
-- red bots beside us: only one starts on us; it is killed, and the others stand back (60 s here).
-- Last, several slain nemeses are due for us at once: one rises, and killing it does not bring the next. Hunters are read from the realm's
-- log (drive.log.realm): how far apart they set out.
-- On a server from before 2027-01-02 the CHECKs about it fail: run it there once to see that it can.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f EASIER %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
local Secure = MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 1) end
local function First(name) return tostring(name or ""):match("^%S+") or "" end
local function Same(a, b) return First(a) ~= "" and First(a) == First(b) end

local bots, healers = {}, {}
local helped, counting, kind, risen = {}, false, 0, {}
local me, foe
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED") ears:RegisterEvent("CHAT_MSG_RAID_BOSS_WHISPER") ears:RegisterEvent("CHAT_MSG_WHISPER")
ears:SetScript("OnEvent", function(_, event, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10)
    if event == "COMBAT_LOG_EVENT_UNFILTERED" then
        -- time, what, source guid, source, flags, target guid, target, flags, spell, its name
        if (a2 == "SPELL_HEAL" or a2 == "SPELL_CAST_SUCCESS" or a2 == "SPELL_AURA_APPLIED") and a4 and a7 and not Same(a4, a7) and
            (Same(a7, me) or Same(a7, foe)) and not Same(a4, me) and not Same(a4, foe) then
            for _, name in ipairs(healers) do
                if Same(a4, name) then
                    local line = ("%s %s: %s -> %s"):format(a2, tostring(a10), First(a4), First(a7))
                    if counting then table.insert(helped, line) end
                    if not counting then kind = kind + 1 end
                    Log((counting and "AID " or "aid outside the fight ") .. line)
                end
            end
        end
        return
    end
    local text = tostring(a1)
    if event == "CHAT_MSG_RAID_BOSS_WHISPER" and text:find("has risen from the grave", 1, true) then table.insert(risen, First(text)) end
    local list = text:match("QABOT (.*)")
    if list then bots = {} for name in list:gmatch("%a+") do table.insert(bots, name) end return end
    list = text:match("QAHEAL (.*)")
    if list then healers = {} for name in list:gmatch("%a+") do table.insert(healers, name) end return end
    Log(event .. ": " .. text:gsub("|", "!"))
end)

local function Target(name) Secure(('ClearTarget() TargetUnit("%s")'):format(name)) wait(0.3) return Same(UnitName("target"), name) end
local function Bring(name)
    for _ = 1, 3 do
        GM(".summon " .. name, 2)
        if Target(name) then
            if UnitIsDeadOrGhost("target") then GM(".revive", 1.5) end
            if not UnitIsDeadOrGhost("target") then return true end
        end
    end
    Log("could not bring " .. name)
end
local function Gather(list, count)
    local here = {}
    for _, name in ipairs(list) do
        if #here < count and Bring(name) then table.insert(here, name) end
    end
    return here
end
local function Flag(on)
    for _ = 1, 5 do
        GM(".unaura all", 0.3)
        GM(".npc add temp 900201", 1.5)
        Secure('TargetUnit("Grix Warbrand")') wait(0.4)
        Secure('InteractUnit("target")') wait(1.2)
        local options = { GetGossipOptions() }
        for i = 1, #options, 2 do
            if options[i]:find(on and "^Flag me" or "^Remove my") then SelectGossipOption((i + 1) / 2) break end
        end
        wait(1) CloseGossip()
        Secure('TargetUnit("Grix Warbrand")') wait(0.3)
        GM(".npc delete", 1)
        if (UnitIsPVPFreeForAll("player") and true or false) == on then break end
    end
    return Check((UnitIsPVPFreeForAll("player") and true or false) == on, "War Mode is " .. (on and "on" or "off"))
end
-- Which of these are after us right now.
local function After(list)
    local found = {}
    for _, name in ipairs(list) do
        if Target(name) and not UnitIsDeadOrGhost("target") and UnitIsUnit("targettarget", "player") then table.insert(found, name) end
    end
    Secure("ClearTarget()")
    return found
end
local function Kill(name)
    if Target(name) then GM(".die", 1.5) Log("KILL " .. name .. " health " .. tostring(UnitHealth("target"))) return true end
end

-- Down to this share of our health. Not .modify hp, which lowers the most we can have along with it.
local function Hurt(share)
    local much = UnitHealth("player") - math.floor(UnitHealthMax("player") * share)
    if much <= 0 then return end
    Secure('TargetUnit("player")') wait(0.2)
    GM(".cheat god off", 0.3) GM(".damage " .. much, 0.3) GM(".cheat god on", 0.3)
end

local function Script()
    me = First(UnitName("player"))
    wait(3)
    GM(".gm off") GM(".cheat god on") GM(".modify speed 1")
    GM(".go xyz -7426.87 1005.31 1.13 1", 8)
    for _ = 1, 40 do if #bots >= 4 and #healers >= 2 then break end wait(3) end
    if not Check(#bots >= 4 and #healers >= 2, ("bots are online (%d, %d healers)"):format(#bots, #healers)) then return end

    -- ---------------------------------------------------------------- off: a fight that is nobody else's
    if UnitIsPVPFreeForAll("player") then Flag(false) end
    local near = Gather(healers, 3)
    Check(#near >= 2, "healers are here: " .. table.concat(near, " "))
    local full = UnitHealthMax("player")
    for _ = 1, 15 do Hurt(0.4) wait(3) if kind > 0 then break end end
    Check(kind > 0, "the healers help while nobody is fighting")
    local fought = {}
    for round = 1, EASIER_ONLY == "aid" and 3 or 1 do
        local on
        foe = nil
        for _, name in ipairs(bots) do            -- one with a monster on it turns to that instead: then another
            if not fought[name] and Bring(name) then
                foe = name
                for _ = 1, 3 do
                    Secure(('TargetUnit("%s") StartAttack()'):format(foe)) wait(1.5)
                    on = UnitCanAttack("target", "player")
                    if on then break end
                    GM(".summon " .. foe, 1)
                end
                if on then break end
            end
        end
        if not Check(on, ("fight %d is on, with %s"):format(round, tostring(foe))) then break end
        fought[foe] = true
        for _, name in ipairs(near) do GM(".summon " .. name, 0.3) end
        wait(3)
        Target(foe) GM(".unaura all", 0.3)        -- what they were given before the fight is not help in it
        Secure('TargetUnit("player")') wait(0.2) GM(".unaura all", 0.3)
        counting = true Log("COUNTING")
        for _ = 1, 9 do
            Hurt(0.4)
            if Target(foe) then
                if UnitIsDeadOrGhost("target") then break end
                GM(".damage " .. math.max(1, math.floor(UnitHealth("target") * 0.15)), 0.3)
                Log(("fight: %s %d%%, us %d%%, %s"):format(foe, 100 * UnitHealth("target") / UnitHealthMax("target"),
                    100 * UnitHealth("player") / full, UnitIsUnit("targettarget", "player") and "on us" or "not on us"))
                Secure("StartAttack()") wait(2.2) Secure("ClearTarget()")
            end
        end
        counting = false
        Check(#helped == 0, ("no healer helped either of us in fight %d (%d)"):format(round, #helped))
        helped = {}
        Kill(foe)
    end
    if EASIER_ONLY == "aid" then return end       -- rts-qa.ps1 -Lua: a file that says so, for this half alone

    -- ---------------------------------------------------------------- on: one at a time, and then some peace
    GM(".modify hp " .. full, 0.5)
    GM(".go xyz 7286.3 -3995 704.5 1", 8)
    local rivals = {}
    for _, name in ipairs(bots) do if name ~= foe then table.insert(rivals, name) end end
    rivals = Gather(rivals, 4)
    Check(#rivals >= 3, "rivals are here: " .. table.concat(rivals, " "))
    for _, name in ipairs(rivals) do GM(".freeze " .. name, 0.3) end
    Flag(true)
    for _, name in ipairs(rivals) do GM(".unfreeze " .. name, 0.05) end
    Log("UNFROZEN")
    local first, since = {}, GetTime()           -- up to a minute of peace is still owed for the one just killed
    local asked
    while #first == 0 and GetTime() - since < 90 do
        wait(0.5) first = After(rivals)
        if #first == 0 and GetTime() - since > 70 and not asked then             -- why not? They tell a GM.
            asked = true
            for i = 1, 3 do SendChatMessage("why", "WHISPER", nil, rivals[i]) wait(0.5) end
        end
    end
    Check(#first > 0, ("one starts on us after %d s: %s"):format(GetTime() - since, table.concat(first, " ")))
    wait(1) first = After(rivals)
    Check(#first <= 1, "no more than one at a time: " .. table.concat(first, " "))
    for _, name in ipairs(first) do Kill(name) end
    Log("KILLED")
    local calm = true
    for _ = 1, 9 do
        wait(3)
        local now = After(rivals)
        if #now > 0 then calm = false Log("already after us: " .. table.concat(now, " ")) for _, name in ipairs(now) do Kill(name) end end
    end
    Check(calm, "the others stood back for half a minute")
    -- Whoever comes for us is killed, so that the next may come: hunters as well (the realm's log says which those are).
    Log("WATCHING")
    local came, watched = 0, GetTime()
    while #risen == 0 and GetTime() - watched < 260 do
        Secure("ClearTarget() TargetNearestEnemyPlayer()") wait(0.4)
        if UnitExists("target") and not UnitIsDeadOrGhost("target") and UnitIsUnit("targettarget", "player") then
            came = came + 1
            Log(("CAME after %d s: %s"):format(GetTime() - watched, tostring(UnitName("target"))))
            GM(".die", 1)
        end
        wait(0.6)
    end
    local minutes = (GetTime() - watched) / 60
    Check(came <= math.ceil(minutes), ("no more than one a minute came for us: %d in %.1f minutes"):format(came, minutes))

    -- ---------------------------------------------------------------- the slain that are due back (easier_bots.sql says when)
    if Check(#risen > 0, "a slain nemesis is back: " .. tostring(risen[1])) then
        wait(2) Bring(risen[1]) Kill(risen[1]) Log("REVENANT KILLED")
        wait(30)
        Check(#risen == 1, ("no other follows it: %d came (%s)"):format(#risen, table.concat(risen, " ")))
    end
end

local script = coroutine.create(function() Script() Log("done") wait(1) ForceQuit() end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at or 0 end
    end
end)
MadosSelfTestScenario = { {"wait", 560}, {"quit"} }
