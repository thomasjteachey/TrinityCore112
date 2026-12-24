-- Ragdoll deaths, the player's own death (client: ragdollDeaths; server: Centurion.DeathThrow.Enable and
-- Centurion.DeathThrow.Players). Run with
--   -Place '2782.1,-1603.5,130.9,1.863' -Sql ragdoll_player_setup.sql
-- and apply ragdoll_player_cleanup.sql afterwards: the character logs out dead.
-- Madosprobe logs in at 1 health, sitting, 3 yd from a hostile Scarlet Sentinel (elite, 55), who kills it.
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
end

local died
local timers = {}
local watcher = CreateFrame("Frame")
watcher:RegisterEvent("PLAYER_DEAD")
watcher:RegisterEvent("PLAYER_REGEN_DISABLED")
watcher:SetScript("OnEvent", function(_, event)
    if event == "PLAYER_REGEN_DISABLED" then
        if not died then Burst("fight", 20) end
        return
    end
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
    Info("end")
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
