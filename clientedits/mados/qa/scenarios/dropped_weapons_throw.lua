-- How far a dropped weapon goes (client: UnitLoose.cpp): only as far as the body does. The Gurubashi Arena as in
-- dropped_weapons.lua, a Defias Taskmaster (two-hander) and a Scarlet Praetorian (sword and shield), each killed twice:
--   by a blow that only just kills (the body drops where it stood, and so do the weapons), and
--   by one of far more than it had left (all of it flies off together).
--   -Place '-13204.6,276.6,22.2,0.6' -Sql scenarios\dropped_weapons_setup.sql -TimeoutSeconds 150
-- Pictures: a burst of 12 a second of each kill ("THROW burst <what> from shot N").
local Secure = MadosQARagdollSecure
local ARENA = { -13204.6, 276.6, 22.2, 0.6 }
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f THROW %s"):format(GetTime(), text))
end
local failed = 0
local function Check(ok, text)
    failed = failed + (ok and 0 or 1)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
seterrorhandler(function(message) Check(false, "LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local shots, burstUntil, burstNext = 0, 0, 0
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shots + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local function Wait(seconds)
    local till = GetTime() + seconds
    while GetTime() < till do coroutine.yield() end
end
local function WaitFor(test, seconds)
    local till = GetTime() + seconds
    while GetTime() < till do
        if test() then return true end
        coroutine.yield()
    end
    return false
end
local function Command(text) SendChatMessage(text, "SAY") end
local function Travel(x, y, z, o)
    Command((".go xyz %.2f %.2f %.2f 0 %.3f"):format(x, y, z, o))
    Wait(0.8)
end
local function Items(unit)
    local items, values = {}, { MadosQALoose(unit) }
    for i = 1, #values, 10 do
        if values[i] <= 2 and values[i + 2] then     -- out of a hand; what is on the back or the hip stays there
            items[values[i]] = { asleep = values[i + 3], away = values[i + 5], x = values[i + 7], y = values[i + 8], z = values[i + 9] }
        end
    end
    return items
end
local function Far(ax, ay, bx, by) return math.sqrt((ax - bx) ^ 2 + (ay - by) ^ 2) end

local dead = {}
local events = CreateFrame("Frame")
events:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
events:SetScript("OnEvent", function(_, _, _, sub, _, _, _, guid)
    if sub == "UNIT_DIED" then dead[guid] = GetTime() end
end)

-- `count`: weapons; `spell`: the last blow, which finds 28 health left; `flies`: it does far more than that.
local function Kill(entry, name, label, count, spell, flies)
    local x, y, z, o = unpack(ARENA)
    Travel(x, y, z, o + math.pi)
    Command((".npc add temp loot %d"):format(entry))
    Wait(0.1)
    Travel(x - 4 * math.cos(o), y - 4 * math.sin(o), z, o)
    local found = WaitFor(function()
        Secure(("TargetUnit('%s')"):format(name))
        return UnitName("target") == name and not UnitIsDead("target")
    end, 5)
    Check(found, label .. ": summoned")
    if not found then return end
    Command((".damage %d"):format(UnitHealth("target") - 28))
    Wait(0.4)
    local guid, health, full = UnitGUID("target"), UnitHealth("target"), UnitHealthMax("target")
    local bx, by
    Burst(label, 3.6)
    Wait(0.4)
    Command((".cast %d triggered"):format(spell))
    if not WaitFor(function() return dead[guid] end, 4) then
        Check(false, label .. ": it did not die")
        return
    end
    WaitFor(function() return MadosQARagdollInfo(guid) end, 1)
    bx, by = select(7, MadosQARagdollInfo(guid))
    if not bx then
        Check(false, label .. ": no limp body")
        return
    end
    local start, first, up = { x, y }, {}, 0          -- where it was summoned: by the time it is limp it is on its way
    WaitFor(function()
        local loose, rest = 0, true
        for hand, item in pairs(Items(guid)) do
            first[hand] = first[hand] or item
            up = math.max(up, item.z - first[hand].z)
            loose, rest = loose + 1, rest and item.asleep
        end
        return loose >= count and rest
    end, 6.5)
    bx, by = select(7, MadosQARagdollInfo(guid))
    local went, loose = Far(bx, by, start[1], start[2]), 0
    Log(("%s: %d of %d health before the blow, the body went %.2f yd"):format(label, health, full, went))
    for hand, item in pairs(Items(guid)) do
        loose = loose + 1
        local from = flies and { x = x, y = y } or first[hand]
        local far = Far(item.x, item.y, from.x, from.y)
        Log(("%s: hand %d's weapon lies %.2f yd from the body and %.2f from where its owner stood or let go of it, and rose %.2f yd at most"):format(label, hand, item.away, far, up))
        Check(item.asleep, ("%s: hand %d's weapon lies still"):format(label, hand))
        if flies then
            Check(math.abs(far - went) < 2.6, ("%s: hand %d's weapon went as far as the body"):format(label, hand))
        else
            Check(far < 1.3 and up < 0.25, ("%s: hand %d's weapon dropped beside the body"):format(label, hand))
        end
    end
    Check(loose == count, ("%s: %d weapons dropped"):format(label, loose))
    if flies then
        Check(went > 5, ("%s: the body flew"):format(label))
    else
        Check(went < 1.5, ("%s: the body dropped where it stood"):format(label))
    end
    WaitFor(function() return GetTime() > burstUntil end, 4)
end

local thread
local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 15, now)
        shots = shots + 1
        Screenshot()
    end
    if thread then
        local ok, message = coroutine.resume(thread)
        if not ok then Check(false, "LUA ERROR " .. tostring(message)) end
        if coroutine.status(thread) == "dead" then
            Log(("RESULT %d failed, %d screenshots"):format(failed, shots))
            thread = nil
            ForceQuit()
        end
    end
end)
function ThrowStart()
    thread = coroutine.create(function()
        -- Fire Blast rank 1 and Pyroblast rank 12.
        Kill(4417, "Defias Taskmaster", "two-hander, plain kill", 1, 2136)
        Kill(4417, "Defias Taskmaster", "two-hander, overkill", 1, 42891, true)
        Kill(9448, "Scarlet Praetorian", "sword and shield, plain kill", 2, 2136)
        Kill(9448, "Scarlet Praetorian", "sword and shield, overkill", 2, 42891, true)
    end)
end

MadosSelfTestScenario = {
    {"wait", 8}, {"cvar", "ragdollDeaths", "1"}, {"cvar", "nameplateShowEnemies", "0"}, {"cvar", "UnitNameNPC", "0"}, {"cvar", "chatBubbles", "0"},
    {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "8"},
    {"run", "FlipCameraYaw(55)"}, {"zoom", -50}, {"wait", 1}, {"zoom", 9}, {"hideui"}, {"wait", 1},
    {"run", "ThrowStart()"}, {"wait", 90}, {"quit"},
}
