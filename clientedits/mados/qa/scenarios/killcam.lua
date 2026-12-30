-- The kill cam (client: Object/ObjectClient/KillCam.cpp, CenturionKillCam.lua; CVar killCam). run_batch.ps1 runs
-- every case: -Only killcam_watch,killcam_move,killcam_release,killcam_escape,killcam_off,killcam_mage,killcam_fall
-- Madosprobe logs in at half health beside something hostile that kills it: a Scarlet Sentinel at
-- '2782.1,-1603.5,130.9,1.863', or two Scarlet Mages (fireballs and frostbolts) at '2224.3,-1783.7,68,2.618'.
-- Apply ragdoll_player_cleanup.sql afterwards: the character logs out dead.
--
-- KILLCAM_MODE (run_batch.ps1 writes it as the first line) is what the dead player does:
--   "watch"    nothing: it plays to its end
--   "move"     steps forward 1.5 s into it
--   "release"  presses Release Spirit 1.5 s into it
--   "escape"   presses Escape 1.5 s into it
--   "hold"     dies with a movement key held down, which must not end it
--   "off"      the option is off: nothing may happen
--   "fall"     dies of a fall: there is no killer, so nothing may happen either
KILLCAM_MODE = KILLCAM_MODE or "watch"
local MODE = KILLCAM_MODE
local Secure = MadosQARagdollSecure or MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f CAM %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end

local QUIET = MODE == "off" or MODE == "fall"
local FILM = MODE == "watch" or MODE == "hold"
local shotCount, finished = 0, false
local filming, nextShot = false, 0
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local died, began, ended, acted, popupAtDeath
local moveOnce, blows = {}, false
local lastState, lastLine = nil, 0
local frames, longest = 0, 0
local played = { killerMoved = 0, nearest = 1e9, farthest = 0, units = 0, maxUnits = 0 }

local function Line(label)
    local why, samples, units, bones, mb, us, worst, at, here, flying, cx, cy, cz, kx, ky, kz, vx, vy, vz = MadosQAKillCam()
    Log(("%s: '%s' %d samples, last %d units %d bones, %.1f MB, sample %d us (worst %d), at %d ms: %d units %d missiles, camera %.1f %.1f %.1f, killer %.1f %.1f %.1f, victim %.1f %.1f %.1f")
        :format(label, why, samples, units, bones, mb, us, worst, at, here, flying, cx, cy, cz, kx, ky, kz, vx, vy, vz))
    return why, at, here, cx, cy, cz, kx, ky, kz, vx, vy, vz
end

local watcher = CreateFrame("Frame")
watcher:RegisterEvent("PLAYER_DEAD")
watcher:SetScript("OnEvent", function()
    if died then return end
    died = GetTime()
    Log("PLAYER_DEAD at shot " .. shotCount)
    Line("death")
end)

watcher:SetScript("OnUpdate", function(_, elapsed)
    local now = GetTime()
    if not blows and UnitHealth("player") < 700 then
        blows, filming = true, FILM
        if MODE == "hold" then
            Secure("StrafeLeftStart()")
        end
        Log("last blows from shot " .. (shotCount + 1))
    end
    if filming and now >= nextShot and (not ended or now < ended + 1.5) and shotCount < 230 then
        nextShot = now + 1 / 12
        shotCount = shotCount + 1
        Screenshot()
    end
    if not died then return end

    local state, name = CenturionKillCam("state")
    if state ~= lastState then
        Log(("state %s -> %s at %.2f s, shot %d, killer %s, popup %s, frame %s"):format(tostring(lastState), state, now - died, shotCount,
            tostring(name), tostring(StaticPopup_Visible("DEATH")), tostring(CenturionKillCamFrame:IsShown())))
        if state == "playing" then
            began = now
        elseif began and not ended then
            ended = now
            Line("end")
        end
        lastState = state
    end
    if state == "playing" then
        frames, longest = frames + 1, math.max(longest, elapsed)
        if now - lastLine > 0.4 then
            lastLine = now
            Line("playing")
        end
        local _, _, _, _, _, _, _, at, here, _, cx, cy, cz, kx, ky, kz, vx, vy, vz = MadosQAKillCam()
        local distance = math.sqrt((cx - kx) ^ 2 + (cy - ky) ^ 2 + (cz - kz) ^ 2)
        played.nearest, played.farthest = math.min(played.nearest, distance), math.max(played.farthest, distance)
        played.maxUnits = math.max(played.maxUnits, here)
        played.vx, played.vy, played.vz = vx, vy, vz
        if now - began > 1.5 and not acted then
            acted = now
            if MODE == "move" then
                Secure("MoveForwardStart()")
                moveOnce.stop = now + 0.2
            elseif MODE == "escape" then
                Secure("ToggleGameMenu()")
            elseif MODE == "release" then
                Check(CenturionKillCamRelease:IsVisible(), "Release Spirit is on screen")
                CenturionKillCamRelease:Click()
            end
        end
    end
    if moveOnce.stop and now >= moveOnce.stop then
        moveOnce.stop = nil
        Secure("MoveForwardStop()")
    end
    -- Decided: two seconds after the end, or four after a death that shows nothing.
    if not finished and (ended and now > ended + 2 or QUIET and now > died + 4 or now > died + 12) then
        finished = true
        if MODE == "hold" then
            Secure("StrafeLeftStop()")
        end
        CamResult()
        if MODE == "off" then
            CamPage()
        else
            ForceQuit()
        end
    end
end)

-- The option's page, for a look at it.
function CamPage()
    CenturionOptions.Open(CenturionCombatOptionsPanel)
    Check(CenturionKillCamCheck and not CenturionKillCamCheck:GetChecked(), "its box is there and not ticked")
    local opened, shot = GetTime(), false
    CreateFrame("Frame"):SetScript("OnUpdate", function()
        if not shot and GetTime() > opened + 1 then
            shot = true
            Screenshot()
        elseif GetTime() > opened + 2.5 then
            ForceQuit()
        end
    end)
end

function CamSit()
    Log(("mode %s, health %s of %s, killCam %s, ragdollDeaths %s"):format(MODE, tostring(UnitHealth("player")), tostring(UnitHealthMax("player")),
        tostring(GetCVar("killCam")), tostring(GetCVar("ragdollDeaths"))))
    if MODE == "hold" or MODE == "fall" then return end
    Secure("SitStandOrDescendStart()")      -- a sitting player cannot dodge, parry or block
end

function CamDefault()
    Check(GetCVarDefault("killCam") == "0", "off by default")
    SetCVar("killCam", MODE == "off" and "0" or "1")
end

function CamResult()
    Check(died, "the player died")
    Line("result")
    if QUIET then
        Check(not began, "it did not play")
        Check(not CenturionKillCamFrame:IsShown(), "nothing of it is on screen")
        Check(StaticPopup_Visible("DEATH"), "the usual popup is up")
        if MODE == "off" then
            local _, samples, _, _, mb = MadosQAKillCam()
            Check(samples == 0 and mb == 0, "nothing was recorded")
        end
        return
    end
    Check(began, "it played")
    if not began then return end
    local seconds = (ended or GetTime()) - began
    Log(("played %.2f s, %d frames, longest %.0f ms, camera %.1f to %.1f yd from the killer's feet, up to %d units"):format(seconds, frames, longest * 1000,
        played.nearest, played.farthest, played.maxUnits))
    Check(ended, "it ended")
    Check(played.maxUnits >= 2, "both are in the picture")
    Check(played.farthest < 14 and played.nearest > 0.5, "the camera stayed behind the killer")
    Check(not CenturionKillCamFrame:IsShown(), "its button is gone")
    if MODE == "watch" or MODE == "hold" then
        Check(seconds > 4.5 and seconds < 5.6, "it played to its end")
        Check(StaticPopup_Visible("DEATH") and UnitIsDead("player") and not UnitIsGhost("player"), "the usual popup is back, nothing was chosen")
    elseif MODE == "move" or MODE == "escape" then
        Check(seconds < 1.8, MODE == "move" and "a step ended it" or "Escape ended it")
        Check(not GameMenuFrame:IsShown(), "no game menu opened")
        Check(StaticPopup_Visible("DEATH"), "the usual popup is back")
    elseif MODE == "release" then
        Check(seconds < 1.8, "Release Spirit ended it")
        Check(UnitIsGhost("player"), "the spirit is released")
    end
end

MadosSelfTestScenario = {
    {"wait", 1}, {"run", "CamDefault()"}, {"zoom", -50}, {"wait", 0.5}, {"zoom", 9}, {"cvar", "ragdollDeaths", "1"},
    {"run", "FlipCameraYaw(65)"},
    {"run", "CamSit()"},
    {"wait", 75},       -- it quits by itself as soon as the case is decided
    {"run", "CamResult()"},
    {"quit"},
}
