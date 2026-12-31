-- Silly movement (client only: UnitSilly.cpp, M2Silly.cpp), CVar sillyMovement. About 75 s, on any realm where the tester is a GM:
--   run_qa.ps1 -Exe <automation build> -Scenario scenarios\silly_moves.lua -Place '1781.4,352.0,-62.2,1.6'
-- fight: at the training dummies he throws himself into every swing, the dummy rings from the blows, and the frame rate with
--   and without it.
-- run: in the Gurubashi Arena he runs in more than one silly way, jumps, leans when he sets off and stops; switched off he
--   is back in the animation.
-- ride: his horse has it too.
-- "CHECK ok/FAIL" lines are the verdict; the bursts are for flop_gif.py. SILLY_ONLY = "run" plays that act alone.
local ARENA = "-13207 275 22.2 0 0.6"

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SILLY %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
local Secure = MadosQASecure
local function Command(text) SendChatMessage(text, "SAY") end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext = 0, 0, 0
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local function wait(seconds) coroutine.yield(seconds) end
local function Side(seconds)            -- the camera goes around him
    MoveViewRightStart(1)
    wait(seconds)
    MoveViewRightStop()
end
-- The most of each number of MadosQASilly while the time runs.
local function Watch(unit, seconds)
    local most = {}
    while seconds > 0 do
        local now = { MadosQASilly(unit) }
        for i, value in ipairs(now) do most[i] = math.max(most[i] or 0, value) end
        wait(0.05)
        seconds = seconds - 0.05
    end
    return most
end
local function Rate(seconds)
    local frames, from = 0, GetTime()
    local counter = CreateFrame("Frame")
    counter:SetScript("OnUpdate", function() frames = frames + 1 end)
    wait(seconds)
    counter:SetScript("OnUpdate", nil)
    return frames / (GetTime() - from)
end

local acts = {}

function acts.fight()
    Command(".go xyz 1783.6 346.0 -62.2 0 4.95")        -- the Expert's dummy is within reach here
    wait(6)
    CameraZoomIn(20)
    CameraZoomOut(6)
    SetCVar("sillyMovement", 0)
    wait(1)
    Check(not MadosQASilly("player"), "off: nothing of it is there")
    local plain = Rate(3)
    SetCVar("sillyMovement", 3)
    wait(0.5)
    local body = MadosQASilly("player")
    Check(body == 1, "on: he has it, arms and legs")
    local silly = Rate(3)
    local _, _, _, _, _, _, _, crowd = MadosQASilly("player")
    Log(("frames a second: %.0f without, %.0f with it on %d units"):format(plain, silly, crowd or 0))
    Command(".gm off")
    wait(0.5)
    Secure("TargetUnit(\"Expert's Training Dummy\")")
    Command(".damage 1")
    Side(0.5)
    Secure("StartAttack()")
    Burst("fight", 9)
    local target, me = {}, {}
    for _ = 1, 9 do
        target, me = Watch("target", 0.5), Watch("player", 0.5)
    end
    Check((me[5] or 0) >= 2, ("he threw himself into %d swings"):format(me[5] or 0))
    Check((target[6] or 0) >= 1, ("the dummy took %d blows"):format(target[6] or 0))
    Secure("StopAttack() ClearTarget()")
    Command(".gm on")
    Command(".combatstop")
end

function acts.run()
    Command(".gm on")
    Command(".go xyz " .. ARENA)
    wait(7)
    SetCVar("sillyMovement", 3)
    CameraZoomIn(20)
    CameraZoomOut(7)
    Side(0.9)
    local ways, kinds, lean = {}, 0, 0
    Burst("run", 14)
    for leg = 1, 5 do
        Secure("MoveForwardStart()")
        Secure(leg % 2 == 1 and "TurnRightStart()" or "TurnLeftStart()")
        local most = Watch("player", 2)
        local _, _, run, way = MadosQASilly("player")
        if leg == 1 then Check((run or 0) > 0.9, ("he runs the silly way (%.2f)"):format(run or 0)) end
        if way and not ways[way] then ways[way] = true kinds = kinds + 1 end
        if leg == 4 then Secure("JumpOrAscendStart()") wait(0.5) end
        Secure("TurnRightStop() TurnLeftStop() MoveForwardStop()")
        local stop = Watch("player", 0.7)
        lean = math.max(lean, most[2] or 0, stop[2] or 0)
    end
    Check(kinds >= 2, ("%d ways of running in 5 runs"):format(kinds))
    Check(lean > 0.12 and lean < 0.65, ("his top was %.2f of his height away at most"):format(lean))
    wait(1.5)
    SetCVar("sillyMovement", 0)
    wait(2)
    Check(not MadosQASilly("player"), "switched off, it is gone")
end

function acts.ride()
    Command(".gm on")
    SetCVar("sillyMovement", 3)
    wait(0.5)
    Command(".cast 458")
    wait(4.5)
    Check(IsMounted(), "on a horse")
    local _, _, _, _, _, _, horse = MadosQASilly("player")
    Check(horse == 1, "the horse has it too")
    CameraZoomOut(4)
    Burst("ride", 4)
    Secure("MoveForwardStart() TurnRightStart()")
    wait(3)
    Secure("TurnRightStop() MoveForwardStop()")
    wait(1.2)
    SetCVar("sillyMovement", 0)
    Dismount()
    wait(1)
end

local script = coroutine.create(function()
    wait(4)
    SetCVar("cameraSmoothStyle", 0)     -- it stays where it is put
    Command(".gm on")
    wait(1)
    for _, name in ipairs({ "fight", "run", "ride" }) do
        if not SILLY_ONLY or (","..SILLY_ONLY..","):find(","..name..",", 1, true) then
            Log("act " .. name)
            acts[name]()
            wait(0.5)
        end
    end
    SetCVar("sillyMovement", 0)
    Log("done")
    wait(1.5)
    ForceQuit()
end)
local pause = 0
CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed)
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
        if now + 1 / 12 >= burstUntil then Log(("burst ends at shot %d"):format(shotCount)) end
    end
    pause = pause - elapsed
    if pause > 0 or coroutine.status(script) == "dead" then return end
    local fine, seconds = coroutine.resume(script)
    if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(seconds)) seconds = 0 ForceQuit() end
    pause = seconds or 0
end)

MadosSelfTestScenario = { {"wait", 130}, {"quit"} }
