-- Death throw at the edge of reachable ground (server: Centurion.DeathThrow). Run with
--   -Place '2443.56,1599.35,66.8,1.18'   (behind a Scarlet Warrior, spawn 44953, near Deathknell)
-- The double jump's data has no reachable ground from 3.5 yd behind the victim on, straight along the throw.
-- The body must come down before that: the log says how far it went, and "CHECK" whether that was short enough.
local VICTIM = "Scarlet Warrior"
local RAGDOLL = "1"
local Secure = MadosQARagdollSecure or MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f RAG %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local shotCount = 0
local function Shot(label)
    shotCount = shotCount + 1
    Log(("shot %d %s"):format(shotCount, label))
    Screenshot()
end

-- Screenshots at 12 a second, for a GIF; the log gives the number of the first and the last.
local burstUntil, burstNext = 0, 0
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local function BurstUpdate(now)
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
        if now + 1 / 12 >= burstUntil then
            Log(("burst ends at shot %d"):format(shotCount))
        end
    end
end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

-- What the body of `unit` is doing; returns the unit's position when it has a body.
local function Info(unit, label)
    if not MadosQARagdollInfo then
        Log(label .. ": no MadosQARagdollInfo in this build")
        return
    end
    local asleep, bodies, particles, size, age, away, x, y, z = MadosQARagdollInfo(unit)
    if asleep == nil then
        Log(label .. ": no body")
        return
    end
    Log(("%s: %s, %d bodies, %d particles, size %.2f, age %.2f, hips %.2f yd from their place, unit at %.2f %.2f %.2f")
        :format(label, asleep and "asleep" or "moving", bodies, particles, size, age, away, x, y, z))
    return x, y, z
end

-- The client's own reckoning of the throw (overkill from the combat packets, scale from the server's world
-- state) against how far the server really moved the body. exact: open ground, nothing cuts the throw short.
local function ThrowCheck(moved, exact)
    if not MadosQARagdollThrow then
        Log("FAIL: no MadosQARagdollThrow in this build")
        return
    end
    local _, overkill, strength, scale, x, y, z = MadosQARagdollThrow()
    local root = math.sqrt(scale)
    local airTime = 2 * 5 * (0.5 + 0.4 * strength) * root / 19.29
    local expected = math.min(7 * strength * root * airTime, 6 * scale)
    if expected < 0.75 then
        expected = 0
    end
    local ok = moved <= expected + 0.4 and (not exact or moved >= expected - 0.4)
    Log(("CHECK %s overkill %.1f%% of full health, strength %.2f, server scale %.2f: expected %.2f yd%s, moved %.2f; body's push %.2f %.2f %.2f")
        :format(ok and "ok" or "FAIL", overkill * 100, strength, scale, expected, exact and "" or " at most", moved, x, y, z))
end

local timers = {}
local function After(seconds, fn)
    table.insert(timers, { at = GetTime() + seconds, fn = fn })
end

local died, last, corpse
local watcher = CreateFrame("Frame")
watcher:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
watcher:SetScript("OnEvent", function(_, _, _, sub, _, _, _, guid, name)
    if not died and (sub == "UNIT_DIED" or sub == "PARTY_KILL") and name == VICTIM then
        died = GetTime()
        corpse = guid       -- the client drops a dead target, so the body is asked for by GUID
        Log(("died: %s, at shot %d"):format(sub, shotCount))
        for _, at in ipairs({ 0.25, 0.8, 1.6, 3.5 }) do
            After(at, function()
                local x, y, z = Info(corpse, "kill")
                if x and last then
                    Log(("the corpse is %.2f yd from where the unit stood (%.2f up)")
                        :format(math.sqrt((x - last[1]) ^ 2 + (y - last[2]) ^ 2), z - last[3]))
                end
            end)
        end
    end
end)
watcher:SetScript("OnUpdate", function()
    local now = GetTime()
    BurstUpdate(now)
    for i = #timers, 1, -1 do
        if now >= timers[i].at then
            table.remove(timers, i).fn()
        end
    end
end)

function RagTarget()
    if not Secure then
        Log("FAIL: no secure-call hook in this build")
        return
    end
    Secure("TargetNearestEnemy()")
    Log(("target %s, health %s, in melee range %s"):format(tostring(UnitName("target")), tostring(UnitHealth("target")),
        tostring(CheckInteractDistance("target", 3))))
end

-- Makes `unit` limp for 4 s under `tune`, then stands it up again.
function RagTrial(unit, tune)
    if not MadosQARagdoll then
        Log("FAIL: no MadosQARagdoll in this build")
        return
    end
    local label = ("trial %s [%s]"):format(unit, tune)
    SetCVar("ragdollTune", tune)
    Burst(label, 3.5)
    MadosQARagdoll(unit)
    for _, at in ipairs({ 0.4, 1.2, 3.2 }) do
        After(at, function()
            local x, y, z = Info(unit, label)
            if x and unit == "target" then
                last = { x, y, z }
            end
        end)
    end
    After(4, function()
        MadosQARagdoll("clear")
        SetCVar("ragdollTune", "")
    end)
end

local STOOD = { 2444.51, 1601.66 }
function RagAttack()
    last = { STOOD[1], STOOD[2], 66.76 }
    Log("ragdollDeaths = " .. tostring(GetCVar("ragdollDeaths")))
    Burst("kill", 6)
    if Secure then
        Secure("StartAttack()")
    end
end

function RagResult()
    Log(("CHECK %s the victim died"):format(died and "ok" or "FAIL"))
    Log(("target dead %s, %d screenshots"):format(tostring(UnitIsDead("target")), shotCount))
    local x, y = Info(corpse or "target", "end")
    if x then
        local went = math.sqrt((x - STOOD[1]) ^ 2 + (y - STOOD[2]) ^ 2)
        Log(("CHECK %s it lies %.2f yd from its spawn, unreachable ground starts at 3.5"):format(went < 3.4 and "ok" or "FAIL", went))
        ThrowCheck(went, false)
    end
end

MadosSelfTestScenario = {
    {"wait", 14}, {"cvar", "ragdollDeaths", "1"},
    {"run", "FlipCameraYaw(65)"}, {"zoom", 1}, {"wait", 2},
    {"run", "RagTarget()"}, {"hideui"},
    {"cvar", "ragdollDeaths", RAGDOLL},
    {"run", "RagTarget()"}, {"run", "RagAttack()"}, {"wait", 14},
    {"run", "RagResult()"},
    {"quit"},
}
