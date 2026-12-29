-- Swinging hair on a chest of the largest size (M2SoftRig::Drape, CM2Cloth::Simulate), in the world: run with
--   -Character Madosshape -Sql hair_in_world_setup.sql -Map 1 -Place '-1777.2,-198.8,-9.0,0.8'
-- and apply hair_in_world_cleanup.sql afterwards. A troll woman with the braids that sink in the furthest, seen from the
-- front: standing still, then a run with a turn, a jump and the stop, 12 pictures a second. The pictures are for the eye.
local Secure = MadosQARagdollSecure or MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f HAIR %s"):format(GetTime(), text))
end
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext = 0, 0, 0
local script, wake = nil, 0
local function wait(seconds)
    coroutine.yield(GetTime() + seconds)
end
local function Shoot(label)
    wait(0.6)
    shotCount = shotCount + 1
    Log(("shot %d %s"):format(shotCount, label))
    Screenshot()
    wait(0.6)
end

local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") else wake = at end
    end
end)

function HairStart()
    script = coroutine.create(function()
        SetCVar("bodyJiggle", 1)
        SetCVar("clothPhysics", 0.5)
        CameraZoomIn(50)
        wait(1.5)
        CameraZoomOut(3.8)
        ShowCloak(false)
        ShowHelm(false)
        FlipCameraYaw(150)
        wait(2)
        local info = { MadosQAClothInfo("player") }
        Check(info[10] and info[10] > 0, ("her hair swings: %s nodes"):format(tostring(info[10])))
        MadosQABodyShape("player", 0)
        Shoot("size 0")
        MadosQABodyShape("player", 1)
        wait(1)
        Shoot("size 4")
        Log(("the run starts at shot %d"):format(shotCount + 1))
        burstNext, burstUntil = GetTime(), GetTime() + 5
        Secure("MoveForwardStart()")
        wait(1.4)
        Secure("TurnLeftStart()")
        wait(0.6)
        Secure("TurnLeftStop()")
        Secure("JumpOrAscendStart()")
        wait(0.1)
        Secure("AscendStop()")
        wait(1.3)
        Secure("MoveForwardStop()")
        wait(2.5)
        Shoot("at rest again")
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 6},
    {"run", "HairStart()"},
    {"wait", 18},
    {"quit"},
}
