-- The kill cam (client: Object/ObjectClient/KillCam.cpp, CenturionKillCam.lua; CVar killCam): seven deaths in one login.
-- Run it with run_batch.ps1 -Only killcam, which also runs killcam_drive.sh: the realm's console raises Madosprobe after
-- every case and moves it to the next place. The client asks for that with a .tga screenshot, all its others are .jpg.
-- It logs in at half health beside a hostile Scarlet Sentinel at '2782.1,-1603.5,130.9,1.863'; the mages (fireballs and
-- frostbolts) are at '2224.3,-1783.7,68'. ragdoll_player_cleanup.sql afterwards: the character logs out dead.
--
-- What the dead player does in each case:
--   off      the option is off: nothing may happen
--   watch    nothing: it plays to its end
--   walk     holds a movement key 1.5 s into it, unreleased: that must not end it
--   escape   presses Escape 1.5 s into it
--   release  presses the usual Release Spirit 1.5 s into it, which must not end it, and a step 1 s later, which does
--   hold     dies to the mages with a movement key held down, which must not end it
--   fall     dies of a fall: there is no killer, so nothing may happen either
local CASES = { "off", "watch", "walk", "escape", "release", "hold", "fall" }
local LIMIT = 100       -- seconds for one case, from the call to the realm to its verdict
local Secure = MadosQARagdollSecure or MadosQASecure
local index, MODE = 0, nil

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f CAM %s: %s"):format(GetTime(), MODE or "-", text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(ok, text)
    Log(("CHECK %s %s: %s"):format(ok and "ok" or "FAIL", MODE or "-", text))
end

local shotCount, nextShot = 0, 0
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local QUIET, FILM
local filming, finished, ready, died, began, ended, acted, moveOnce, stepped, blows, lastState, lastLine, frames, longest, played, started

local function NextCase()
    index = index + 1
    MODE = CASES[index]
    QUIET, FILM = MODE == "off" or MODE == "fall", MODE == "watch" or MODE == "hold"
    filming, finished, ready, died, began, ended, acted, moveOnce, blows = false, false, false, nil, nil, nil, nil, {}, false
    lastState, lastLine, frames, longest, stepped = nil, 0, 0, 0, nil
    played = { nearest = 1e9, farthest = 0, maxUnits = 0 }
    started = GetTime()
    SetCVar("killCam", MODE == "off" and "0" or "1")
    Log("case begins")
end

local function CallRealm()
    SetCVar("screenshotFormat", "tga")
    Screenshot()
    shotCount = shotCount + 1
    Log(("shot %d calls the realm"):format(shotCount))
end

local function Line(label)
    local why, samples, units, bones, mb, us, worst, at, here, flying, cx, cy, cz, kx, ky, kz, vx, vy, vz = MadosQAKillCam()
    Log(("%s: '%s' %d samples, last %d units %d bones, %.1f MB, sample %d us (worst %d), at %d ms: %d units %d missiles, camera %.1f %.1f %.1f, killer %.1f %.1f %.1f, victim %.1f %.1f %.1f")
        :format(label, why, samples, units, bones, mb, us, worst, at, here, flying, cx, cy, cz, kx, ky, kz, vx, vy, vz))
    return why, at, here, cx, cy, cz, kx, ky, kz, vx, vy, vz
end

-- The case is over, decided or not: the realm raises the character for the next one, call for call.
local function Done()
    finished = GetTime()
    if MODE == "hold" then
        Secure("StrafeLeftStop()")
    end
    if CASES[index + 1] then
        CallRealm()
    else
        CamPage()
    end
end

local watcher = CreateFrame("Frame")
watcher:RegisterEvent("PLAYER_DEAD")
watcher:SetScript("OnEvent", function()
    if died or not MODE then return end
    died = GetTime()
    Log("PLAYER_DEAD at shot " .. shotCount)
    Line("death")
end)

watcher:SetScript("OnUpdate", function(_, elapsed)
    local now = GetTime()
    if not MODE then return end
    if finished then
        if CASES[index + 1] and now > finished + 1 then
            NextCase()
        end
        return
    end
    if now > started + LIMIT then
        Check(false, "decided in time")
        Line("late")
        Done()
        return
    end
    if not ready and not died and not UnitIsDeadOrGhost("player") then
        -- Alive again, or just logged in. The call's picture is taken by now.
        ready = true
        SetCVar("screenshotFormat", "jpeg")
        CamSit()
    end
    if ready and not died and not blows and UnitHealth("player") < 900 then
        blows, filming = true, FILM
        if MODE == "hold" then
            Secure("StrafeLeftStart()")
        end
        Log("last blows from shot " .. (shotCount + 1))
    end
    if filming and now >= nextShot and shotCount < 600 then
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
        played.off = math.max(played.off or 0, KillerOff(cx, cy, cz, kx, ky, kz, vx, vy, vz))
        played.vx, played.vy, played.vz = vx, vy, vz
        if not UnitIsGhost("player") then
            played.boxGone = played.boxGone or not StaticPopup_Visible("DEATH")
        end
        if now - began > 1.5 and not acted then
            acted = now
            if MODE == "walk" then
                Secure("MoveForwardStart()")
                moveOnce.stop = now + 0.2
            elseif MODE == "escape" then
                Secure("ToggleGameMenu()")
            elseif MODE == "release" then
                local popup = StaticPopup_Visible("DEATH")
                Check(popup and _G[popup .. "Button1"]:IsVisible(), "the usual Release Spirit is on screen")
                if popup then _G[popup .. "Button1"]:Click() end
                Check(CenturionKillCam("state") == "playing", "releasing alone does not end it")
                moveOnce.start = now + 1
            end
        end
    end
    if moveOnce.start and now >= moveOnce.start then
        moveOnce.start, moveOnce.stop = nil, now + 0.2
        Check(state == "playing", "it still plays a second after the release")
        stepped = now
        Secure("MoveForwardStart()")
    end
    if moveOnce.stop and now >= moveOnce.stop then
        moveOnce.stop = nil
        Secure("MoveForwardStop()")
    end
    -- Decided: two seconds after the end, or four after a death that shows nothing. Then the next case.
    if ended and now > ended + 2 or QUIET and now > died + 4 or now > died + 12 then
        CamResult()
        Done()
    end
end)

-- Degrees between the middle of the picture and the killer's head, both taken as two yards tall. The picture reaches
-- some 26 degrees up and down.
function KillerOff(cx, cy, cz, kx, ky, kz, vx, vy, vz)
    local hx, hy, hz = kx - cx, ky - cy, kz + 1.9 - cz
    local fx, fy, fz = hx + (vx - kx) * 0.7, hy + (vy - ky) * 0.7, hz + (vz - kz - 0.8) * 0.7
    local across, along = math.sqrt(hx * hx + hy * hy), math.sqrt(fx * fx + fy * fy)
    return math.abs(math.deg(math.atan2(hz, across) - math.atan2(fz, along)))
end

-- The option's page, for a look at it.
function CamPage()
    CenturionOptions.Open(CenturionCombatOptionsPanel)
    Check(CenturionKillCamCheck and CenturionKillCamCheck:GetChecked(), "its box is on the page and ticked")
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

function CamStart()
    Check(GetCVarDefault("killCam") == "1", "on by default")
    NextCase()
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
    Check(began - died > 0.4 and began - died < 0.7, ("it was there %.2f s after the death"):format(began - died))
    local seconds = (ended or GetTime()) - began
    Log(("played %.2f s, %d frames, longest %.0f ms, camera %.1f to %.1f yd from the killer's feet, up to %d units"):format(seconds, frames, longest * 1000,
        played.nearest, played.farthest, played.maxUnits))
    Check(ended, "it ended")
    Check(played.maxUnits >= 2, "both are in the picture")
    Check(played.farthest < 14 and played.nearest > 0.5, "the camera stayed behind the killer")
    Check(played.off < 22, ("the killer stayed in the picture, at most %.0f degrees off its middle"):format(played.off))
    Check(not CenturionKillCamFrame:IsShown(), "its words are gone")
    Check(not played.boxGone, "the usual popup was up all the while")
    if MODE == "watch" or MODE == "hold" or MODE == "walk" then
        -- half a second live, the body falling, and the five recorded ones
        Check(seconds > 5.1 and seconds < 6.3, "it played to its end")
        Check(StaticPopup_Visible("DEATH") and UnitIsDead("player") and not UnitIsGhost("player"), "nothing was chosen for the player")
    elseif MODE == "escape" then
        Check(seconds < 1.8, "Escape ended it")
        Check(not GameMenuFrame:IsShown(), "no game menu opened")
        Check(StaticPopup_Visible("DEATH"), "the usual popup is still up")
    elseif MODE == "release" then
        Check(UnitIsGhost("player"), "the spirit is released")
        -- The picture stays until the spirit is at its graveyard.
        Check(stepped and ended and ended - stepped < 1.5, "a step ended it")
    end
end

MadosSelfTestScenario = {
    {"cvar", "ragdollDeaths", "1"}, {"zoom", -50}, {"wait", 0.5}, {"zoom", 9}, {"run", "FlipCameraYaw(65)"},
    {"run", "CamStart()"},
    {"wait", 720},      -- it quits by itself after the last case
    {"quit"},
}
