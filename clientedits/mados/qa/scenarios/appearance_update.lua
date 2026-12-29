-- A look that changes on a character the client already holds: the server sends new PLAYER_BYTES (skin, face) and
-- PLAYER_BYTES_2 (beard, body size) and the model must follow. Another player who logs back in after a paid appearance
-- change reaches the client the same way, because it keeps him in memory for a while after he leaves.
-- Madosprobe, with -Place '-1777.2,-198.8,-9.0,0.8' -Map 1. MadosQALook (automation builds) hands the client the packet;
-- the server is not asked, so nothing is saved.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f LOOK %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local function wait(seconds) coroutine.yield(seconds) end
local function Shoot(label) Log("shot " .. label) Screenshot() wait(1) end
local function Size() return (select(5, MadosQABodyShape("player"))) end

local function Main()
    CameraZoomIn(50) wait(1) CameraZoomOut(2.6) FlipCameraYaw(150) wait(2)
    local _, _, skin, face, beard, size = MadosQALook()
    Check(skin, ("the look: skin %s face %s beard %s size %s"):format(tostring(skin), tostring(face), tostring(beard), tostring(size)))
    if not skin then return end
    local other = face == 5 and 3 or 5
    MadosQALook(skin, face, beard, 0) wait(0.5)
    Check(Size() == 0, "size 0: " .. tostring(Size()))
    Shoot("before")
    for step = 1, 4 do
        MadosQALook(skin, face, beard, step) wait(0.3)
        Check(Size() == step / 4, ("size %d of 4 without a relog: %s"):format(step, tostring(Size())))
    end
    Shoot("size 4")
    local drawn = MadosQALook(skin, other, beard, 4) wait(1)
    Check(drawn == other, ("face %d -> %d: drawn %s"):format(face, other, tostring(drawn)))
    Shoot("another face")
    MadosQALook(skin, face, beard, size) wait(0.5)
    Check(Size() == size / 4 and (MadosQALook()) == face, "the old look is back")
end

function LookStart()
    local script, left = coroutine.create(Main), 0
    CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed)
        left = left - elapsed
        if left > 0 or coroutine.status(script) == "dead" then return end
        local fine, pause = coroutine.resume(script)
        if not fine then Log("LUA ERROR " .. tostring(pause)) end
        if coroutine.status(script) == "dead" then Log("done") ForceQuit() end
        left = pause or 0
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "cameraSmoothStyle", "0"}, {"hideui"}, {"wait", 5},
    {"run", "LookStart()"},
    {"wait", 25},
    {"quit"},
}
