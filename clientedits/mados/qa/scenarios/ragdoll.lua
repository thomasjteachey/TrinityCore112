-- Ragdoll deaths (client: ragdollDeaths; server: Centurion.DeathThrow.Enable). Run with
--   -Place '1936.4,1571.2,83.4,0'   (Deathknell, 3 yd west of a standing Mindless Zombie, spawn 44974; the ground
--   east of it is clear for 45 yd, more than any throw at the usual settings needs)
-- One run tries the body out several ways, so a slow build is not spent on one setting:
--   1. trials: a living unit is made limp (MadosQARagdoll) under different ragdollTune settings,
--      with a burst of screenshots as it falls and a log line of what the body is doing;
--   2. the kill: the warrior kills the zombie with one swing; a burst of screenshots, and the log says how far the server
--      moved the corpse (the death throw), and whether that is what the client makes of the overkill and the server's scale.
-- Every screenshot is logged as "shot N ...": N is the file number in the run folder.
-- Set RAGDOLL = "0" to see the stock death animation in the kill for comparison.
local VICTIM = "Mindless Zombie"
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

-- The client's own reckoning of the throw (overkill from the combat packets, settings from the server's world
-- states) against how far the server really moved the body. exact: open ground, nothing cuts the throw short.
local function ThrowCheck(moved, exact)
    if not MadosQARagdollThrow then
        Log("FAIL: no MadosQARagdollThrow in this build")
        return
    end
    local _, overkill, expected, x, y, z, full, fullOverkill = MadosQARagdollThrow()
    if expected < 0.75 then
        expected = 0
    end
    local ok = moved <= expected + 0.6 and (not exact or moved >= expected - 0.6)
    Log(("CHECK %s overkill %.1f%% of full health, server throws %.1f yd at %.0f%%: expected %.2f yd%s, moved %.2f; body's push %.2f %.2f %.2f")
        :format(ok and "ok" or "FAIL", overkill * 100, full, fullOverkill * 100, expected, exact and "" or " at most", moved, x, y, z))
end

local timers = {}
local function After(seconds, fn)
    table.insert(timers, { at = GetTime() + seconds, fn = fn })
end

local died, last, lastGuid, corpse     -- last: where lastGuid, the unit of the trial, stood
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
                if x and last and lastGuid == corpse then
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
                last, lastGuid = { x, y, z }, UnitGUID(unit)
            end
        end)
    end
    After(4, function()
        MadosQARagdoll("clear")
        SetCVar("ragdollTune", "")
    end)
end

function RagAttack()
    Log("ragdollDeaths = " .. tostring(GetCVar("ragdollDeaths")))
    if MadosQARagdollThrow then
        Log(("before the kill the server throws %.1f yd at %.2f overkill"):format(select(7, MadosQARagdollThrow())))
    end
    Burst("kill", 6)
    if Secure then
        Secure("StartAttack()")
    end
end

function RagResult()
    Log(("CHECK %s the victim died"):format(died and "ok" or "FAIL"))
    Log(("target dead %s, %d screenshots"):format(tostring(UnitIsDead("target")), shotCount))
    if corpse then
        local x, y = Info(corpse, "end")
        if x and last and lastGuid ~= corpse then
            Log("CHECK SKIPPED: the trial was on another unit, so where the victim stood is not known")
        elseif x and last then
            ThrowCheck(math.sqrt((x - last[1]) ^ 2 + (y - last[2]) ^ 2), true)
        end
    end
end

MadosSelfTestScenario = {
    {"wait", 14}, {"cvar", "ragdollDeaths", "1"},
    {"run", "FlipCameraYaw(40)"}, {"cvar", "nameplateShowEnemies", "0"}, {"zoom", -50}, {"wait", 1}, {"zoom", 9}, {"wait", 2},
    {"run", "RagTarget()"}, {"hideui"},
    {"run", "RagTrial('target', '')"}, {"wait", 5.5},
    {"run", "RagTrial('player', '')"}, {"wait", 5.5},
    {"cvar", "ragdollDeaths", RAGDOLL},
    {"run", "RagTarget()"}, {"run", "RagAttack()"}, {"wait", 9},
    {"run", "RagResult()"},
    {"quit"},
}
