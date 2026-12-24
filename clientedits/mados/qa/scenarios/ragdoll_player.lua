-- Ragdoll deaths, the player's own death (client: ragdollDeaths; server: Centurion.DeathThrow.Enable and
-- Centurion.DeathThrow.Players). Run with
--   -Place '2782.1,-1603.5,130.9,1.863' -Sql ragdoll_player_setup.sql
-- and apply ragdoll_player_cleanup.sql afterwards: the character logs out dead.
-- Madosprobe logs in at half health, sitting, 3 yd from a hostile Scarlet Sentinel (elite, 55), who kills it.
-- Screenshots 0.25, 0.8, 1.6 and 3.5 s after the death; the log says how far the server threw the body
-- from where it stood, and how far its hips lie from where the server has the unit.
local PLACE = { 2782.1, -1603.5, 130.9 }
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

local function Info(label)
    if not MadosQARagdollInfo then
        Log(label .. ": no MadosQARagdollInfo in this build")
        return
    end
    local asleep, bodies, particles, size, age, away, x, y, z = MadosQARagdollInfo("player")
    if asleep == nil then
        Log(label .. ": no body")
        return
    end
    Log(("%s: %s, %d bodies, %d particles, size %.2f, age %.2f, hips %.2f yd from their place; the unit is at %.2f %.2f %.2f, %.2f yd from where it stood (%.2f up)")
        :format(label, asleep and "asleep" or "moving", bodies, particles, size, age, away, x, y, z,
            math.sqrt((x - PLACE[1]) ^ 2 + (y - PLACE[2]) ^ 2), z - PLACE[3]))
    return math.sqrt((x - PLACE[1]) ^ 2 + (y - PLACE[2]) ^ 2)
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

local died, filming
local timers = {}
local watcher = CreateFrame("Frame")
watcher:RegisterEvent("PLAYER_DEAD")
watcher:SetScript("OnEvent", function(_, event)
    if died then return end
    died = GetTime()
    Log("PLAYER_DEAD at shot " .. shotCount)
    burstUntil = died + 5
    for _, at in ipairs({ 0.25, 0.8, 1.6, 3.5 }) do
        table.insert(timers, { at = died + at, fn = function()
            Info("death")
        end })
    end
end)
watcher:SetScript("OnUpdate", function()
    local now = GetTime()
    if not filming and UnitHealth("player") < 500 then
        filming = true
        Burst("last blows", 25)
    end
    BurstUpdate(now)
    for i = #timers, 1, -1 do
        if now >= timers[i].at then
            table.remove(timers, i).fn()
        end
    end
end)

function RagSit()
    Log(("health %s of %s, ragdollDeaths = %s"):format(tostring(UnitHealth("player")), tostring(UnitHealthMax("player")), tostring(GetCVar("ragdollDeaths"))))
    if Secure then
        Secure("SitStandOrDescendStart()")      -- a sitting player cannot dodge, parry or block
    end
end

function RagBefore()
    Shot("before")
end

function RagResult()
    Log(("CHECK %s the player died"):format(died and "ok" or "FAIL"))
    Log(("dead %s, health %s, %d screenshots"):format(tostring(UnitIsDead("player")), tostring(UnitHealth("player")), shotCount))
    local went = Info("end")
    if went then
        ThrowCheck(went, false)
    end
end

MadosSelfTestScenario = {
    {"wait", 1}, {"hideui"}, {"zoom", 6}, {"wait", 5}, {"cvar", "ragdollDeaths", "1"},
    {"run", "FlipCameraYaw(65)"},
    {"run", "RagSit()"}, {"wait", 3},
    {"run", "RagBefore()"},
    {"wait", 35},
    {"run", "RagResult()"},
    {"quit"},
}
