-- The War for Tanaris: whoever rides rides fast, and the client and the server agree about it. Run with
-- tools/tanaris/realm/rts-qa.ps1 -Drive tanaris_ride_drive.sh -Sql tanaris_ride_setup.sql.
-- Madosprobe mounts beside the Core, rides north over the flats for eight seconds and stops. Every tenth of a second
-- the log's DRIFT check compares the step on the map with the speed: a jump backwards or a stretched step is a rubber band.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f RIDE %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local Secure = MadosQASecure

local script, wake = nil, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shoot(label) wait(0.3) Log("shot " .. label) Screenshot() wait(0.3) end
local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local ok, till = coroutine.resume(script)
        if not ok then Log("LUA ERROR " .. tostring(till)) end
        if coroutine.status(script) == "dead" then script = nil else wake = till or 0 end
    end
end)

-- Steps in thousandths of the map, longest and shortest while under way, and turns backwards.
local function Ride(label, seconds)
    Secure("MoveForwardStart()")
    wait(1)
    local lastX, lastY = GetPlayerMapPosition("player")
    local lastT, speeds, back, dirX, dirY = GetTime(), {}, 0, nil, nil
    local till = GetTime() + seconds
    while GetTime() < till do
        wait(0.2)
        local x, y = GetPlayerMapPosition("player")
        local dx, dy, dt = x - lastX, y - lastY, GetTime() - lastT
        if dirX and dx * dirX + dy * dirY < 0 then back = back + 1 end
        table.insert(speeds, math.sqrt(dx * dx + (dy / 1.5) * (dy / 1.5)) / dt * 1000)
        dirX, dirY, lastX, lastY, lastT = dx, dy, x, y, GetTime()
    end
    Secure("MoveForwardStop()")
    table.sort(speeds)
    Log(("%s: GetUnitSpeed %.1f, map steps a second min %.3f median %.3f max %.3f, %d backwards"):format(label,
        GetUnitSpeed("player"), speeds[1] or 0, speeds[math.ceil(#speeds / 2)] or 0, speeds[#speeds] or 0, back))
end

function RideAll()
    script = coroutine.create(function()
        for _ = 1, 100 do
            if CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown() then break end
            wait(1)
        end
        wait(20)            -- the gates, and tanaris_ride_drive.sh puts us on the flats
        SetMapToCurrentZone()
        Ride("on foot", 4)
        wait(1)
        Secure("CastSpellByName(GetSpellInfo(6653))")
        wait(5)
        Log("mounted: " .. (IsMounted() and "yes" or "no") .. ", speed " .. GetUnitSpeed("player"))
        CameraZoomOut(8)
        Shoot("mounted")
        Ride("riding", 7)
        Log("stopped")
        Shoot("stopped")
        wait(8)             -- the drive script asks the server where we stand
        local x, y = GetPlayerMapPosition("player")
        Log(("still at %.4f %.4f"):format(x, y))
        Secure("Dismount()")
        wait(2)
        Ride("on foot again", 4)
        Log("CHECK done")
        table.insert(MadosSelfTestScenario, {"quit"})
    end)
end

MadosSelfTestScenario = {
    {"wait", 5}, {"cvar", "cameraSmoothStyle", "0"}, {"run", "RideAll()"}, {"wait", 100}, {"wait", 60},
}
