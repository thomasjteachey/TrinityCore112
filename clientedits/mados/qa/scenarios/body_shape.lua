-- Body shapes (Engine/Source/Model2/M2Soft.h) in the world, with -Place '-1777.2,-198.8,-9.0,0.8' -Map 1. Once with
-- -Character Madosshape, the orc woman that body_shape_create.lua makes at size 3 of 4 (run that first), and once as
-- Madosprobe, an orc man from before there were body shapes.
-- Standing at 0, half and full from the front and the side, then a run and a stop. The log says how far the parts swayed.
local Secure = MadosQARagdollSecure or MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f SHAPE %s"):format(GetTime(), text))
end
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext, most = 0, 0, 0, 0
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
local function Away()
    local parts, a, b = MadosQABodyShape("player")
    return parts and math.max(a, b)
end

local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
    most = math.max(most, Away() or 0)
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") else wake = at end
    end
end)

local female = UnitSex("player") == 3
local function Set(size, jiggle)
    SetCVar("bodyJiggle", jiggle)
    MadosQABodyShape("player", size)
end

local function Run(label)
    wait(1.5)
    most = 0
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + 2.4
    Secure("MoveForwardStart()")
    wait(1.4)
    Secure("MoveForwardStop()")
    wait(1.4)
    local swayed = most
    wait(1.5)
    return swayed, Away()
end

function ShapeStart()
    Check(tonumber(GetCVarDefault("bodyJiggle")) == 0.5, "bodyJiggle starts at a half: " .. tostring(GetCVarDefault("bodyJiggle")))
    script = coroutine.create(function()
        CameraZoomIn(50)
        wait(1.5)
        CameraZoomOut(2.6)
        ShowCloak(false)
        FlipCameraYaw(150)
        wait(2)
        local parts, _, _, sections, size = MadosQABodyShape("player")
        Check(size == (female and 0.75 or 0), "the size the server sent: " .. tostring(size))
        Check(parts == (female and 2 or 1), ("%s: %s parts, named by %s sections of the mesh"):format(female and "woman" or "man", tostring(parts), tostring(sections)))
        Check((sections or 0) > 0, "the mesh names the parts")
        for _, view in ipairs({ "front", "side" }) do
            for _, size in ipairs({ 0, 0.5, 1 }) do
                Set(size, 0)
                Shoot(view .. " " .. size)
            end
            FlipCameraYaw(-65)
            wait(1)
        end
        CameraZoomOut(1.5)
        Set(0, 1)
        local swayed = Run("off")
        Check(swayed == 0, ("size 0: it does not move by itself (%.3f)"):format(swayed))
        Set(0.6, 1)
        local rest
        swayed, rest = Run("on")
        Check(swayed > 0.01 and swayed < 0.12, ("on: swayed at most %.3f yd"):format(swayed))
        Check(rest < 0.01, ("and came to rest: %.4f yd"):format(rest))
        Set(0, 0)
        wait(0.3)
        Shoot("off again")
        Check(Away() == 0, "off takes effect at once")
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 6},
    {"run", "ShapeStart()"},
    {"wait", 36},
    {"quit"},
}
