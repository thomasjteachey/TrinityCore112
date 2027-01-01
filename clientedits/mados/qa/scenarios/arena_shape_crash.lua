-- A shapeshifted fighter on the screen over the Gurubashi Arena who changes back, or into something else, in the middle of a
-- swing of the upper body: that crashed client 1.00106 (the old shape was freed while he still pointed at its model). Run with
-- arena_shape_crash_drive.sh, which points the screen at Madosprobe itself. Two minutes; an old client does not reach DONE.
local Look = CenturionArenaScreen_GetState

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SCREEN %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()

local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        wait(0)
    end
    return true
end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end



local Live = CenturionArenaScreen_GetLive
local function Secure(code) MadosQASecure(code) end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm visible on")
    GM(".gm fly on")
    GM(".cheat cooldown on")
    SetCVar("cameraDistanceMaxFactor", "1")
    GM(".go xyz -13219.5 245.1 43 0 1.0974", 3)
    CameraZoomIn(50)
    Check(Until(60, Live), "the screen shows him")
    wait(4)
    Shot("as himself")
    local pictures, shouts, SHOUT = 0, 0, (GetSpellInfo(6673))
    for round = 1, 10 do
        local side = round % 2 == 1 and "StrafeLeft" or "StrafeRight"
        GM(".unaura 6673", 0.3)
        GM(".modify rage 100", 0.3)
        GM(".morph 49", 2.5)
        if round == 1 then Shot("as somebody else") end
        Secure(side .. "Start()")
        wait(0.8)
        GM(".cast 6673", 0.15)
        GM(round % 3 == 0 and ".morph 50" or ".demorph", 1.2)
        if UnitBuff("player", SHOUT) then shouts = shouts + 1 end      -- without it there was no swing, and nothing tested
        Secure(side .. "Stop()")
        wait(1)
        GM(".demorph", 0.5)
        local title, cost = Live()
        if title then pictures = pictures + 1 end
        Log(("round %d over: %s, takes %s"):format(round, tostring(title), tostring(cost)))
    end
    Shot("as himself again")
    Check(pictures >= 8, "he was on the screen in " .. pictures .. " of 10 rounds")
    Check(shouts >= 8, "he shouted in " .. shouts .. " of 10 rounds")
    GM(".cheat cooldown off")
    Log("DONE")
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
