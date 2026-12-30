-- Dropped weapons (client: ragdollDeaths, UnitLoose.cpp). Madosprobe (dagger and shield), run with
--   -Place '3077.4,-562.4,126.9,0.72' -Sql scenarios\dropped_weapons_setup.sql
-- (Tirisfal, a Scarlet camp: Captain Melrache with a two-handed sword and two Scarlet Bodyguards with sword and shield,
-- all within 4 yd of each other. They need about 5 minutes to come back between runs.)
--   1. the captain made limp alive and stood up again: the sword leaves the hand and is back in it at once;
--   2. the three killed one by one: what each held lies on the ground beside it, still, within reach;
--   3. an explosion beside the last one (MadosQAShove), then a real Thunder Clap: they move, and come to rest again;
--   4. the player made limp with sheathed weapons (nothing drops) and with drawn ones (both drop);
--   5. the hearthstone with everything on the move, then ragdollDeaths off: nothing is left behind.
-- Pictures: a burst of 12 a second of each kill and shove; the log ("DROP burst <what> from shot N") has their numbers.
local Secure = MadosQARagdollSecure
local CAPTAIN, GUARD = "Captain Melrache", "Scarlet Bodyguard"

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
local function Resting(unit)
    local asleep = MadosQARagdollInfo(unit)
    for _, item in ipairs(Items(unit)) do
        if item.loose and not item.asleep then
            return false
        end
    end
    return asleep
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
    Log(("%s: hips %.2f yd from their place, size %.2f"):format(label, hips, size))
end

local corpses, facingError, travelled = {}, false, false
local events = CreateFrame("Frame")
events:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
events:RegisterEvent("UI_ERROR_MESSAGE")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:SetScript("OnEvent", function(_, event, a, sub, _, _, _, guid, name)
    if event == "UI_ERROR_MESSAGE" then
        facingError = facingError or a == ERR_BADATTACKFACING
    elseif event == "PLAYER_ENTERING_WORLD" then
        travelled = true
    elseif sub == "UNIT_DIED" and (name == CAPTAIN or name == GUARD) then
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

local function Kill(name, label)
    Secure(("ClearTarget() TargetUnit('%s')"):format(name))
    if UnitName("target") ~= name or UnitIsDead("target") then
        Secure("TargetNearestEnemy()")
    end
    if UnitName("target") ~= name or UnitIsDead("target") then
        Check(false, ("%s: no living %s to target (%s)"):format(label, name, tostring(UnitName("target"))))
        return
    end
    local guid, count = UnitGUID("target"), #corpses
    Log(("%s: target %s, health %d"):format(label, UnitName("target"), UnitHealth("target")))
    Describe("target", label .. " before")
    facingError = false
    Secure("StartAttack()")
    local died = WaitFor(function()
        if facingError then
            facingError = false
            Secure("TurnLeftStart()")
            Wait(0.25)
            Secure("TurnLeftStop()")
        end
        return #corpses > count
    end, 25)
    if not died then
        Check(false, label .. ": it did not die")
        return
    end
    Burst(label, 3.5)
    local corpse = corpses[#corpses]
    Wait(0.4)
    Describe(corpse.guid, label .. " 0.4 s")
    Check(corpse.guid == guid, label .. ": the target died")
    if not WaitFor(function() return Resting(corpse.guid) end, 7) then
        Check(false, label .. ": still moving after 7 s")
    end
    CheckLying(corpse.guid, label, name == CAPTAIN and 1 or 2)
    return corpse
end

local function Counts(label, items, all)
    local moving, bodies, explosions, count = MadosQALooseCounts()
    Check(moving == items and bodies == items and explosions == 0 and (not all or count == all),
        ("%s: %d items and %d bodies on the move, %d explosions to come, %d loose items in all"):format(label, moving, bodies, explosions, count))
end

-- An explosion from `start` near `corpse`: body and items move, and are still again on the ground.
local function Shoved(corpse, label, start)
    local before = Items(corpse.guid)
    Burst(label, 3.5)
    Wait(0.3)
    start()
    local moved, body = {}, false
    if not WaitFor(function()
        body = body or MadosQARagdollInfo(corpse.guid) == false
        for i, item in ipairs(Items(corpse.guid)) do
            moved[i] = moved[i] or (item.loose and not item.asleep)
        end
        return body and moved[1] and (moved[2] or not before[2])
    end, 3) then
        Check(false, ("%s: body %s, items %s %s"):format(label, body and "moved" or "still", tostring(moved[1]), tostring(moved[2])))
    else
        Check(true, label .. ": the body and all it dropped moved")
    end
    if not WaitFor(function() return Resting(corpse.guid) end, 8) then
        Check(false, label .. ": still moving after 8 s")
    end
    CheckLying(corpse.guid, label, #before)
end

local function Main()
    if not Secure or not MadosQALooseCounts then
        Check(false, "not a build with dropped weapons and the self-test functions")
        return
    end
    -- 1. there and back
    Secure(("TargetUnit('%s')"):format(CAPTAIN))
    Describe("target", "alive")
    MadosQARagdoll("target")
    Wait(0.5)
    local _, loose = Held("target")
    Check(loose == 1, ("limp alive: %d loose"):format(loose))
    MadosQARagdoll("clear")
    Wait(0.1)
    local held
    held, loose = Held("target")
    Check(held == 1 and loose == 0, ("stood up: %d in the hands, %d loose"):format(held, loose))
    Counts("stood up", 0, 0)

    -- 2. the kills; the last one with bare fists, for a short throw
    local captain = Kill(CAPTAIN, "captain")
    Kill(GUARD, "guard")
    Secure("ClearCursor() PickupInventoryItem(16) PutItemInBackpack()")
    Wait(1)
    local last = Kill(GUARD, "guard2")
    Shot("all three")

    -- 3. shoves
    if last then
        local x, y = select(7, MadosQARagdollInfo(last.guid))
        GoTo(x, y, 3)
        Wait(1)
        Shoved(last, "shove", function() MadosQAShove(last.guid, -1, 0.5, 8) end)
        Secure("CastSpellByName('Bloodrage')")
        Wait(1.6)
        Log(("rage %d"):format(UnitPower("player")))
        Shoved(last, "thunderclap", function() Secure("CastSpellByName('Thunder Clap')") end)
    end

    -- 4. the player: sheathed weapons stay, drawn ones drop
    Secure("EquipItemByName('Rondel')")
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

    -- 5. nothing left behind: the hearthstone takes everything out of view in the middle of its fall
    Secure("UseItemByName('Hearthstone')")
    Wait(9.4)
    for _, corpse in ipairs(corpses) do
        MadosQAShove(corpse.guid, 0.6, 0.6, 5)
    end
    MadosQARagdoll("player")
    Wait(0.25)
    local moving, bodies, _, count = MadosQALooseCounts()
    Check(moving >= 3 and bodies >= 2 and count == 7, ("before the journey: %d items and %d bodies on the move, %d items in all"):format(moving, bodies, count))
    travelled = false
    Check(WaitFor(function() return travelled end, 40), "the hearthstone worked")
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
    SetCVar("ragdollDeaths", "1")
end

local thread = nil
local function Finish()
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
    {"run", "DropStart()"}, {"wait", 200}, {"quit"},
}
