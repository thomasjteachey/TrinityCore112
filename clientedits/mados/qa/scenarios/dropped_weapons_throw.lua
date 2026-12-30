-- How far a dropped weapon goes (client: UnitLoose.cpp): only as far as the body does. The Gurubashi Arena as in
-- dropped_weapons.lua, a Defias Taskmaster (two-hander) and a Scarlet Praetorian (sword and shield), each killed twice:
--   by a blow that only just kills (the body drops where it stood, and so do the weapons), and
--   by one of twice its health (20 yd: all of it flies off together).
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
        table.insert(items, { hand = values[i], loose = values[i + 2], asleep = values[i + 3], away = values[i + 5], x = values[i + 7], y = values[i + 8], z = values[i + 9] })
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

-- `rank`: of Fire Blast, which hits at once; `spare`: the health it finds (nil: all of it).
local function Kill(entry, name, label, rank, spare)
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
    if spare then
        Command((".damage %d"):format(UnitHealth("target") - spare))
        Wait(0.4)
    end
    local guid, health, full = UnitGUID("target"), UnitHealth("target"), UnitHealthMax("target")
    local held, from = Items("target"), nil
    Burst(label, 3.6)
    Wait(0.4)
    held = Items("target")
    Command((".cast %d triggered"):format(rank))
    if not WaitFor(function()
        if not dead[guid] then held = Items(guid) end
        return dead[guid]
    end, 4) then
        Check(false, label .. ": it did not die")
        return
    end
    WaitFor(function() return MadosQARagdollInfo(guid) end, 1)
    local bx, by = select(7, MadosQARagdollInfo(guid))
    if not bx then
        Check(false, label .. ": no limp body")
        return
    end
    from = { bx, by }
    local up = 0
    WaitFor(function()
        local rest = true
        for i, item in ipairs(Items(guid)) do
            if held[i] then up = math.max(up, item.z - held[i].z) end
            rest = rest and (not item.loose or item.asleep)
        end
        return rest
    end, 6.5)
    bx, by = select(7, MadosQARagdollInfo(guid))
    local went = Far(bx, by, from[1], from[2])
    Log(("%s: %d of %d health before the blow, the body went %.2f yd"):format(label, health, full, went))
    local now = Items(guid)
    Check(#now > 0, ("%s: %d weapons"):format(label, #now))
    for i, item in ipairs(now) do
        local far = held[i] and Far(item.x, item.y, held[i].x, held[i].y) or -1
        Log(("%s: weapon %d lies %.2f yd from the body and %.2f from where it was held, %.2f yd above that at most"):format(label, i, item.away, far, up))
        Check(item.loose and item.asleep, ("%s: weapon %d lies still"):format(label, i))
        if spare then
            Check(far >= 0 and far < 1.3 and up < 0.25, ("%s: weapon %d dropped beside the body"):format(label, i))
        else
            Check(math.abs(far - went) < 2.6, ("%s: weapon %d went as far as the body"):format(label, i))
        end
    end
    if spare then
        Check(went < 1.5, ("%s: the body dropped where it stood"):format(label))
    else
        Check(went > 5, ("%s: the body flew"):format(label))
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
        Kill(4417, "Defias Taskmaster", "two-hander, plain kill", 2136, 28)
        Kill(4417, "Defias Taskmaster", "two-hander, overkill", 42873)
        Kill(9448, "Scarlet Praetorian", "sword and shield, plain kill", 2136, 28)
    end)
end

MadosSelfTestScenario = {
    {"wait", 8}, {"cvar", "ragdollDeaths", "1"}, {"cvar", "nameplateShowEnemies", "0"}, {"cvar", "UnitNameNPC", "0"},
    {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "8"},
    {"run", "FlipCameraYaw(55)"}, {"zoom", -50}, {"wait", 1}, {"zoom", 9}, {"hideui"}, {"wait", 1},
    {"run", "ThrowStart()"}, {"wait", 90}, {"quit"},
}
