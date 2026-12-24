-- Ragdoll deaths (client: ragdollDeaths; server: Centurion.DeathThrow.Enable). Run with
--   -Place '1942.6,1571.2,83.6,3.14'   (Deathknell, 3 yd in front of a standing Mindless Zombie)
-- One run tries the body out several ways, so a slow build is not spent on one setting:
--   1. trials: a living unit is made limp (MadosQARagdoll) under different ragdollTune settings,
--      with screenshots as it falls and a log line of what the body is doing;
--   2. the kill: the warrior kills the zombie with one swing; screenshots 0.25, 0.8, 1.6 and 3.5 s
--      after the death, and the log says how far the server moved the corpse (the death throw).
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

local timers = {}
local function After(seconds, fn)
    table.insert(timers, { at = GetTime() + seconds, fn = fn })
end

local died, last
local watcher = CreateFrame("Frame")
watcher:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
watcher:SetScript("OnEvent", function(_, _, _, sub, _, _, _, _, name)
    if not died and (sub == "UNIT_DIED" or sub == "PARTY_KILL") and name == VICTIM then
        died = GetTime()
        Log("died: " .. sub)
        for _, at in ipairs({ 0.25, 0.8, 1.6, 3.5 }) do
            After(at, function()
                Shot(("kill +%.2f s"):format(GetTime() - died))
                local x, y, z = Info("target", "kill")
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
    Secure(('TargetUnit("%s")'):format(VICTIM))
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
    MadosQARagdoll(unit)
    for _, at in ipairs({ 0.4, 1.2, 3.2 }) do
        After(at, function()
            Shot(("%s +%.1f s"):format(label, at))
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

function RagAttack()
    Log("ragdollDeaths = " .. tostring(GetCVar("ragdollDeaths")))
    if Secure then
        Secure("StartAttack()")
    end
end

function RagResult()
    Log(("CHECK %s the victim died"):format(died and "ok" or "FAIL"))
    Log(("target dead %s, %d screenshots"):format(tostring(UnitIsDead("target")), shotCount))
    Info("target", "end")
end

MadosSelfTestScenario = {
    {"wait", 14}, {"cvar", "ragdollDeaths", "1"},
    {"run", "FlipCameraYaw(65)"}, {"zoom", 6}, {"wait", 2},
    {"run", "RagTarget()"},
    {"run", "RagTrial('target', '')"}, {"wait", 5.5},
    {"run", "RagTrial('target', 'bend=40')"}, {"wait", 5.5},
    {"run", "RagTrial('target', 'push=7,lift=4')"}, {"wait", 5.5},
    {"run", "RagTrial('player', '')"}, {"wait", 5.5},
    {"run", "RagTrial('player', 'bend=0,fold=20,drag=0.4')"}, {"wait", 5.5},
    {"cvar", "ragdollDeaths", RAGDOLL},
    {"run", "RagAttack()"}, {"wait", 9},
    {"run", "RagResult()"},
    {"quit"},
}
