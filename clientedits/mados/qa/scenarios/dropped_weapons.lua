-- Dropped weapons (client: ragdollDeaths, UnitLoose.cpp). Madosprobe (dagger and shield, a GM on CenturionDev), run with
--   -Place '-13204.6,276.6,22.2,0.6' -Sql scenarios\dropped_weapons_setup.sql
-- (the floor of the Gurubashi Arena, flat and empty; the fighters are summoned in front of the player).
--   1. a Defias Taskmaster with a two-handed sword, made limp alive and stood up again: the sword leaves the hand and
--      is back in it at once; then killed: it lies on the ground beside him, still, within reach;
--   2. the same for a Scarlet Praetorian with sword and shield;
--   3. a Goblin Sapper Charge beside both, then a Thunder Clap: all of it moves, and comes to rest again;
--   4. the player made limp with sheathed weapons (nothing drops) and with drawn ones (both drop);
--   5. the corpses go after 30 s: what they had dropped goes with them;
--   6. a Scarlet camp in a tower in Tirisfal, whose people stand inside the floor: the same on a building's floor. (They
--      need about 5 minutes to come back between runs.) Then far away with everything on the move, and ragdollDeaths
--      off: nothing is left behind;
--   7. the Death Physics slider at 5 %: of two that die in the same blast one goes limp and drops one thing, the other
--      plays its animation with its weapons in its hands, and both lie where the server has them.
-- Pictures: a burst of 12 a second of each kill and shove; the log ("DROP burst <what> from shot N") has their numbers.
local Secure = MadosQARagdollSecure
local TASKMASTER, PRAETORIAN, CAPTAIN, GUARD = "Defias Taskmaster", "Scarlet Praetorian", "Captain Melrache", "Scarlet Bodyguard"
local ITEMS = { [TASKMASTER] = 1, [PRAETORIAN] = 2, [CAPTAIN] = 1, [GUARD] = 2 }
local ARENA = { -13204.6, 276.6, 22.2, 0.6 }
local BOOTY_BAY = { -14297.2, 531, 8.8, 4 }
local TOWER = { 3077.4, -562.4, 126.9, 0.72 }

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f DROP %s"):format(GetTime(), text))
end
local failed = 0
local function Check(ok, text)
    failed = failed + (ok and 0 or 1)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
seterrorhandler(function(message) Check(false, "LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shots, burstUntil, burstNext = 0, 0, 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shots + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

-- What `unit` (a unit or a GUID) holds or has dropped.
local function Items(unit)
    local items, values = {}, { MadosQALoose(unit) }
    for i = 1, #values, 10 do
        table.insert(items, { hand = values[i], file = values[i + 1], loose = values[i + 2], asleep = values[i + 3], age = values[i + 4],
            away = values[i + 5], gap = values[i + 6], x = values[i + 7], y = values[i + 8], z = values[i + 9] })
    end
    return items
end
local function Held(unit)       -- in a hand or from one, not sheathed: how many, and how many of them loose
    local held, loose = 0, 0
    for _, item in ipairs(Items(unit)) do
        held = held + (item.hand <= 2 and 1 or 0)
        loose = loose + (item.loose and 1 or 0)
    end
    return held, loose
end
local function Describe(unit, label)
    for _, item in ipairs(Items(unit)) do
        Log(("%s: %s at %d, %s, age %.2f, %.2f yd from the unit, lowest point %.3f over the ground, at %.2f %.2f %.2f"):format(label, item.file,
            item.hand, not item.loose and "held" or item.asleep and "still" or "moving", item.age, item.away, item.gap, item.x, item.y, item.z))
    end
end
-- The heights it all goes by: a corpse's own place, the floor found under it, and each item as reckoned and as drawn.
local function Ground(unit, label)
    local v = { MadosQALooseGround(unit) }
    if not v[1] then
        Check(false, label .. ": nothing known about the ground")
        return
    end
    Log(("%s ground: the unit is at %.3f, ground from 1 yd up %.3f, from 0.35 yd up %.3f"):format(label, v[1], v[2], v[3]))
    for i = 4, #v, 8 do
        Log(("%s ground: item at %d, floor %.3f, reckoned %.3f to %.3f, ground %.3f to %.3f, drawn %.3f to %.3f"):format(label, unpack(v, i, i + 7)))
        Check(math.abs(v[i + 6] - v[i + 2]) < 0.1 and math.abs(v[i + 7] - v[i + 3]) < 0.1, ("%s: item at %d is drawn where it is reckoned to be"):format(label, v[i]))
        Check(v[i + 6] > v[i + 1] - 0.15 and v[i + 6] < v[i + 1] + 0.25, ("%s: item at %d lies on the floor (%.2f)"):format(label, v[i], v[i + 6] - v[i + 1]))
    end
end
local function ItemsRest(unit)
    for _, item in ipairs(Items(unit)) do
        if item.loose and not item.asleep then
            return false
        end
    end
    return true
end
-- After it came to rest: all it held lies on the ground, near.
local function CheckLying(unit, label, expected)
    local _, _, _, size, _, hips = MadosQARagdollInfo(unit)
    if not size then
        Check(false, label .. ": no body")
        return
    end
    Describe(unit, label)
    local held, loose = Held(unit)
    Check(loose == expected, ("%s: %d of %d items lie loose, expected %d"):format(label, loose, held, expected))
    local reach = math.min(6, math.max(1.2, 1 + 0.9 * size))
    for _, item in ipairs(Items(unit)) do
        if item.loose then
            Check(item.asleep, ("%s: %s is still"):format(label, item.file))
            Check(math.abs(item.gap) < 0.1, ("%s: %s lies on the ground (%.3f)"):format(label, item.file, item.gap))
            Check(item.away < reach + 0.1, ("%s: %s is %.2f yd away, reach %.2f"):format(label, item.file, item.away, reach))
        end
    end
    Log(("%s: hips %.2f yd from their place, size %.2f, body %s"):format(label, hips, size, MadosQARagdollInfo(unit) and "still" or "moving"))
end

local corpses, facingError = {}, false
local events = CreateFrame("Frame")
events:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
events:RegisterEvent("UI_ERROR_MESSAGE")
events:SetScript("OnEvent", function(_, event, a, sub, _, _, _, guid, name)
    if event == "UI_ERROR_MESSAGE" then
        facingError = facingError or a == ERR_BADATTACKFACING
    elseif sub == "UNIT_DIED" and ITEMS[name] then
        table.insert(corpses, { guid = guid, name = name, at = GetTime() })
        Log(("died: %s %s"):format(name, guid))
    end
end)

local function Wait(seconds)
    local till = GetTime() + seconds
    while GetTime() < till do
        coroutine.yield()
    end
end
local function WaitFor(test, seconds)
    local till = GetTime() + seconds
    while GetTime() < till do
        if test() then
            return true
        end
        coroutine.yield()
    end
    return false
end

-- Turns to x, y and walks up to `stop` yd of it.
local function GoTo(x, y, stop)
    local function Off()
        local _, facing, _, px, py = MadosQAPadState()
        local want = math.atan2(y - py, x - px)
        return (want - facing + math.pi) % (2 * math.pi) - math.pi, math.sqrt((x - px) ^ 2 + (y - py) ^ 2)
    end
    local off = Off()
    Secure(off > 0 and "TurnLeftStart()" or "TurnRightStart()")
    WaitFor(function() local now = Off() return math.abs(now) < 0.12 or now * off < 0 end, 3)
    Secure("TurnLeftStop() TurnRightStop()")
    if select(2, Off()) > stop then
        Secure("MoveForwardStart()")
        WaitFor(function() return select(2, Off()) < stop end, 4)
        Secure("MoveForwardStop()")
    end
    Log(("walked to %.1f yd"):format(select(2, Off())))
end

local function Command(text)
    SendChatMessage(text, "SAY")
end
-- Stands the player at `x, y, z` facing `o`.
local function Travel(x, y, z, o)
    Command((".go xyz %.2f %.2f %.2f 0 %.3f"):format(x, y, z, o))
    local there = WaitFor(function()
        local _, _, _, px, py = MadosQAPadState()
        return math.abs(px - x) < 1 and math.abs(py - y) < 1
    end, 20)
    Check(there, (".go to %.0f %.0f"):format(x, y))
    return there
end
-- A fighter in the arena, 3 yd in front of the player and facing them.
local function Summon(entry, name)
    local x, y, z, o = unpack(ARENA)
    Travel(x, y, z, o + math.pi)
    Command((".npc add temp loot %d"):format(entry))
    Wait(0.1)
    Travel(x - 3 * math.cos(o), y - 3 * math.sin(o), z, o)
    local found = WaitFor(function()
        Secure(("TargetUnit('%s')"):format(name))
        return UnitName("target") == name and not UnitIsDead("target")
    end, 5)
    Check(found, "summoned " .. name)
    return found
end

-- Whittled down first, so that the last blow throws the body a few yards and not twenty.
local function Kill(name, label, spare)
    if UnitName("target") ~= name or UnitIsDead("target") then
        Secure(("ClearTarget() TargetUnit('%s')"):format(name))
    end
    if UnitName("target") ~= name or UnitIsDead("target") then
        Secure("TargetNearestEnemy()")
    end
    if UnitName("target") ~= name or UnitIsDead("target") then
        Check(false, ("%s: no living %s to target (%s)"):format(label, name, tostring(UnitName("target"))))
        return
    end
    local guid, count = UnitGUID("target"), #corpses
    Log(("%s: target %s, health %d"):format(label, UnitName("target"), UnitHealth("target")))
    if spare and UnitHealth("target") > spare then
        Command((".damage %d"):format(UnitHealth("target") - spare))
        Wait(0.4)
        Log(("%s: whittled down to %d"):format(label, UnitHealth("target")))
    end
    Describe("target", label .. " before")
    facingError = false
    Secure("StartAttack()")
    Burst(label, 25)
    local died = WaitFor(function()
        if facingError then
            facingError = false
            Secure("TurnLeftStart()")
            Wait(0.25)
            Secure("TurnLeftStop()")
        end
        return #corpses > count
    end, 25)
    burstUntil = GetTime() + 3.5
    if not died then
        Check(false, label .. ": it did not die")
        burstUntil = 0
        return
    end
    local corpse = corpses[#corpses]
    Log(("%s: died about shot %d"):format(label, shots))
    Wait(0.4)
    Describe(corpse.guid, label .. " 0.4 s")
    Check(corpse.guid == guid, label .. ": the target died")
    if not WaitFor(function() return ItemsRest(corpse.guid) end, 6.5) then
        Check(false, label .. ": items still moving after 7 s")
    end
    CheckLying(corpse.guid, label, ITEMS[name])
    Ground(corpse.guid, label)
    WaitFor(function() return GetTime() > burstUntil end, 4)
    Shot(label .. " at rest")
    return corpse
end

-- What is loose in all may be more: the client keeps a unit that is gone until it needs its place for another.
local function Counts(label, items, expected)
    local moving, bodies, explosions, count = MadosQALooseCounts()
    Check(moving == items and bodies == expected and explosions == 0,
        ("%s: %d items and %d bodies on the move, %d explosions to come, %d loose items in all"):format(label, moving, bodies, explosions, count))
end

-- The body itself: it may take 12 s (its own limit) after its flight, however long its weapons took.
local function CheckBodyRests(corpse, label)
    WaitFor(function() return corpse.still end, corpse.at + 15 - GetTime())
    Check(corpse.still and corpse.still < 15, ("%s: the body came to rest %s s after death"):format(label, corpse.still and ("%.1f"):format(corpse.still) or "not even 15"))
end

-- An explosion from `start` near each of `list`: bodies and items move, and are still again on the ground.
local function Shoved(list, label, start)
    local moved = {}
    Burst(label, 3.5)
    Wait(0.3)
    start()
    local all = WaitFor(function()
        local all = true
        for i, corpse in ipairs(list) do
            moved[i] = moved[i] or {}
            moved[i][0] = moved[i][0] or MadosQARagdollInfo(corpse.guid) == false
            all = all and moved[i][0]
            for k, item in ipairs(Items(corpse.guid)) do
                moved[i][k] = moved[i][k] or (item.loose and not item.asleep)
                all = all and (moved[i][k] or not item.loose)
            end
        end
        return all
    end, 3)
    Check(all, label .. ": the bodies and all they dropped moved")
    if not WaitFor(function()
        for _, corpse in ipairs(list) do
            if not ItemsRest(corpse.guid) then return false end
        end
        return true
    end, 7) then
        Check(false, label .. ": items still moving after 7 s")
    end
    for i, corpse in ipairs(list) do
        CheckLying(corpse.guid, label .. " " .. i, ITEMS[corpse.name])
        Ground(corpse.guid, label .. " " .. i)
    end
    WaitFor(function() return GetTime() > burstUntil end, 4)
    Shot(label .. " at rest")
end

-- What one look at the ground costs here; the items on the move share 32 a frame, and a few more each.
local function RayCost(label)
    if MadosQARayCost then
        Log(("%s: a look at the ground takes %.1f us, at most %.1f"):format(label, MadosQARayCost()))
    end
end

-- The slider at its lowest. Where the server has a body is where it is once the client has been told anew: after a
-- journey out of sight and back.
local function Slider()
    if not MadosQABodyPlace then
        Log("a build without the slider")
        return
    end
    SetCVar("ragdollDeaths", "0.05")
    for _, fighter in ipairs({ { 4417, TASKMASTER }, { 9448, PRAETORIAN } }) do
        if not Summon(unpack(fighter)) then return end
    end
    -- Only now: the .go of the second summoning ends the fight, and the first is healed.
    for _, name in ipairs({ TASKMASTER, PRAETORIAN }) do
        Secure(("TargetUnit('%s')"):format(name))
        Command((".damage %d"):format(UnitHealth("target") - 200))
        Wait(0.4)
        Log(("slider: %s whittled down to %d"):format(tostring(UnitName("target")), UnitHealth("target")))
    end
    local before = #corpses
    Secure("TargetUnit('player')")
    Burst("slider", 5)
    Wait(0.2)
    Command(".cast 13241 triggered")
    if not WaitFor(function() return #corpses >= before + 2 end, 6) then
        Check(false, "slider: the blast did not kill both")
        return
    end
    Wait(0.6)
    local limp, loose, lay = 0, 0, {}
    for i = 1, 2 do
        local guid = corpses[before + i].guid
        limp = limp + (select(7, MadosQABodyPlace(guid)) and 1 or 0)
        loose = loose + select(2, Held(guid))
        Describe(guid, "slider " .. i)
    end
    Check(limp == 1 and loose == 1, ("slider: %d of 2 bodies limp, %d items dropped, expected 1 and 1"):format(limp, loose))
    Counts("slider", 1, 1)
    Wait(5)
    for i = 1, 2 do
        local guid = corpses[before + i].guid
        local x, y, z, modelX, modelY, modelZ, isLimp = MadosQABodyPlace(guid)
        lay[i] = { x, y, z }
        if isLimp then
            local _, _, _, size, _, hips = MadosQARagdollInfo(guid)
            Check(hips < 0.5 * size + 0.1, ("slider %d: the limp body lies %.2f yd from its unit, size %.2f"):format(i, hips, size))
        elseif x then
            local off = math.sqrt((modelX - x) ^ 2 + (modelY - y) ^ 2 + (modelZ - z) ^ 2)
            Check(off < 0.15 and Held(guid) == ITEMS[corpses[before + i].name],
                ("slider %d: the other lies %.2f yd from its unit, %d weapons in its hands"):format(i, off, Held(guid)))
        end
    end
    Shot("slider at rest")
    if not Travel(unpack(BOOTY_BAY)) then return end
    local gone = WaitFor(function()
        return not MadosQABodyPlace(corpses[before + 1].guid) and not MadosQABodyPlace(corpses[before + 2].guid)
    end, 5)
    Check(gone, "slider: both out of sight")
    if not Travel(unpack(ARENA)) then return end
    for i = 1, 2 do
        local guid = corpses[before + i].guid
        local back = WaitFor(function() return MadosQABodyPlace(guid) end, 6)
        local x, y, z = MadosQABodyPlace(guid)
        local off = back and lay[i][1] and math.sqrt((lay[i][1] - x) ^ 2 + (lay[i][2] - y) ^ 2 + (lay[i][3] - z) ^ 2)
        Check(off and off < 0.3, ("slider %d: it lay %s yd from where the server has it"):format(i, off and ("%.2f"):format(off) or "an unknown number of"))
    end
end

local function Main()
    if not Secure or not MadosQALooseGround then
        Check(false, "not a build with dropped weapons and the self-test functions")
        return
    end
    RayCost("arena")

    -- 1. there and back, and the kill
    if not Summon(4417, TASKMASTER) then return end
    MadosQARagdoll("target")
    Wait(0.4)
    local _, loose = Held("target")
    Check(loose == 1, ("limp alive: %d loose"):format(loose))
    MadosQARagdoll("clear")
    Wait(0.1)
    local held
    held, loose = Held("target")
    Check(held == 1 and loose == 0, ("stood up: %d in the hands, %d loose"):format(held, loose))
    Counts("stood up", 0, 0)
    local first = Kill(TASKMASTER, "taskmaster", 300)

    -- 2. sword and shield
    if not Summon(9448, PRAETORIAN) then return end
    local second = Kill(PRAETORIAN, "praetorian", 300)

    -- 3. shoves
    if first and second then
        CheckBodyRests(first, "taskmaster")
        CheckBodyRests(second, "praetorian")
        local x, y = select(7, MadosQARagdollInfo(second.guid))
        GoTo(x, y, 3)
        Secure("TargetUnit('player')")
        Shoved({ first, second }, "sapper", function() Command(".cast 13241 triggered") end)
        Secure("CastSpellByName('Bloodrage')")
        Wait(1.6)
        Log(("rage %d"):format(UnitPower("player")))
        x, y = select(7, MadosQARagdollInfo(second.guid))
        if x then
            GoTo(x, y, 3)
            Shoved({ second }, "thunderclap", function() Secure("CastSpellByName('Thunder Clap')") end)
        end
    end

    -- 4. the player: sheathed weapons stay, drawn ones drop
    WaitFor(function() return not UnitAffectingCombat("player") end, 8)
    Wait(1.5)
    for pass = 1, 2 do
        held = Held("player")
        local label = held == 0 and "sheathed" or "drawn"
        Describe("player", label)
        Burst("player " .. label, 2)
        MadosQARagdoll("player")
        Wait(2.2)
        Describe("player", label .. " limp")
        _, loose = Held("player")
        Check(loose == held and (held == 0 or held == 2), ("the player's %s weapons: %d in the hands, %d dropped"):format(label, held, loose))
        MadosQARagdoll("clear")
        Wait(0.3)
        _, loose = Held("player")
        Check(loose == 0, label .. ": all back when it stands up")
        if pass == 1 then
            Secure("ToggleSheath()")
            Wait(2)
            Check((held == 0) ~= (Held("player") == 0), "ToggleSheath changed it")
        end
    end

    -- 5. gone with their corpses
    Check(WaitFor(function()
        return not (first and MadosQABodyPlace(first.guid)) and not (second and MadosQABodyPlace(second.guid))
    end, 30), "the corpses are gone")
    Counts("after the corpses", 0, 0)

    -- 6. on a building's floor, then out of view in the middle of a fall
    if not Travel(unpack(TOWER)) then return end
    Wait(5)
    Secure("UIParent:Hide()")
    RayCost("tower")
    local camp = {}
    for i, name in ipairs({ CAPTAIN, GUARD, GUARD }) do
        camp[i] = Kill(name, "tower " .. i)
        Wait(0.5)
    end
    for i, corpse in pairs(camp) do
        CheckBodyRests(corpse, "tower " .. i)
    end
    for _, corpse in pairs(camp) do
        MadosQAShove(corpse.guid, 0.6, 0.6, 5)
    end
    MadosQARagdoll("player")
    Wait(0.25)
    local moving, bodies, _, count = MadosQALooseCounts()
    Check(moving >= 3 and bodies >= 2 and count >= 5, ("before the journey: %d items and %d bodies on the move, %d items in all"):format(moving, bodies, count))
    if not Travel(unpack(ARENA)) then return end
    Wait(3)
    MadosQARagdoll("clear")
    Wait(0.2)
    Counts("after the journey", 0, 0)
    MadosQARagdoll("player")
    Wait(0.3)
    _, loose = Held("player")
    SetCVar("ragdollDeaths", "0")
    Wait(0.2)
    Check(loose == 2 and select(2, Held("player")) == 0, ("ragdollDeaths off: %d were loose, none is"):format(loose))
    Counts("switched off", 0, 0)
    Slider()
end

local thread = nil
local function Finish()
    SetCVar("ragdollDeaths", "1")
    Log(("RESULT %d failed, %d screenshots"):format(failed, shots))
    thread = nil
    ForceQuit()
end

local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shots = shots + 1
        Screenshot()
    end
    for _, corpse in ipairs(corpses) do
        if not corpse.still and MadosQARagdollInfo(corpse.guid) then
            corpse.still = now - corpse.at
        end
    end
    if thread then
        local ok, message = coroutine.resume(thread)
        if not ok then
            Check(false, "LUA ERROR " .. tostring(message))
        end
        if coroutine.status(thread) == "dead" then
            Finish()
        end
    end
end)
function DropStart()
    thread = coroutine.create(Main)
end

MadosSelfTestScenario = {
    {"wait", 12}, {"cvar", "ragdollDeaths", "1"}, {"cvar", "nameplateShowEnemies", "0"}, {"cvar", "UnitNameNPC", "0"},
    {"run", "FlipCameraYaw(40)"}, {"zoom", -50}, {"wait", 1}, {"zoom", 10}, {"hideui"}, {"wait", 2},
    {"run", "DropStart()"}, {"wait", 210}, {"quit"},
}
