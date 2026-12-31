-- The flop key (client: UnitFlop.cpp; server: Flop.cpp) and the silly graphics (SillyGraphics.cpp). About 140 s:
--   run_qa.ps1 -Exe <automation build> -Scenario scenarios\flop.lua -Place '1781.4,352.0,-62.2,1.6'
-- flat: running with the key held down he goes limp, slides a little way and lies still; the held key does nothing until he
--   jumps, then he runs on. A second flop from a stand stays where it is.
-- keys: each movement key, pressed anew, gets him up and moves him, lying still or still rolling; no words about it.
-- refused: in a fight; and a fight that starts while he lies there gets him up.
-- hill, stairs: from a stand at the top of a slope in Dun Morogh, and of the temple steps in Zul'Farrak, he rolls down;
--   filmed for flop_gif.py.
-- looks: a picture of the same view with each of the silly graphics, and the frame rate with each.
-- "CHECK ok/FAIL" lines are the verdict. FLOP_ONLY = "hill,looks" (before the rest of the script) plays those acts alone.
local FLAT = "-13207 275 22.2 0 0.6"             -- the Gurubashi Arena; beside the training dummies he ends in the slime
local HILL = "-5766.3 -538.9 417.4 0 0.38"
local STAIRS = "1884.5 1262.0 41.9 209 4.71"
local VIEW = "-5601.0 -482.0 397.2 0 2.6"       -- Kharanos

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f FLOP %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
local Secure = MadosQASecure
local function Command(text) SendChatMessage(text, "SAY") end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext = 0, 0, 0
local function Shot(label)
    Screenshot()
    shotCount = shotCount + 1
    Log(("shot %d %s"):format(shotCount, label))
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

local function wait(seconds) coroutine.yield(seconds) end
local function Body()       -- where the unit is while a body is drawn
    local asleep, _, _, _, _, away = MadosQARagdollInfo("player")
    if asleep == nil then return end
    local x, y, z = MadosQAMovement()
    return x, y, z, asleep, away
end
local function Until(what, seconds)
    local left = seconds
    while left > 0 and not what() do wait(0.05) left = left - 0.05 end
    return left > 0, seconds - left
end
local function IsDown() return (CenturionFlop_IsDown()) end
local function Rests() local down, rolling = CenturionFlop_IsDown() return down and not rolling end
local function Far(x1, y1, z1, x2, y2, z2) return math.sqrt((x1 - x2) ^ 2 + (y1 - y2) ^ 2), z2 - z1 end

local acts = {}

function acts.flat()
    Command(".gm on")
    Command(".go xyz " .. FLAT)
    wait(7)
    CameraZoomOut(5)
    wait(1)
    Secure("MoveForwardStart()")
    wait(0.7)
    CenturionFlop_Key()
    local down, after = Until(IsDown, 2)
    Check(down, ("limp %.2f s after the key"):format(after))
    Burst("flat", 2.2)
    wait(0.1)
    local x, y, z = Body()
    Check(x, "the body is drawn")
    if not x then return end
    local rests, seconds = Until(Rests, 5)
    local x2, y2, z2, _, away = Body()
    Check(x2, "and is there after " .. ("%.1f s"):format(seconds))
    if not x2 then Secure("MoveForwardStop()") return end
    local slid = Far(x, y, z, x2, y2, z2)
    Check(rests and slid > 0.8 and slid < 7, ("slid %.1f yd and lay still after %.1f s; the hips lie %.2f yd from the unit"):format(slid, seconds, away))
    wait(1.5)
    local x3, y3, z3 = Body()
    Check(IsDown() and x3 and Far(x2, y2, z2, x3, y3, z3) < 0.1, "the held key moves nobody")
    Shot("lying")
    Secure("JumpOrAscendStart()")
    wait(0.1)
    Check(not IsDown(), "jump gets him up")
    wait(0.15)
    Shot("getting up")
    Check(not Body(), "the body is gone")
    wait(0.6)
    Secure("MoveForwardStop()")
    local x4, y4, z4 = MadosQAMovement()
    Check(Far(x3, y3, z3, x4, y4, z4) > 1.5, "and the held key makes him run on")
    wait(0.5)
    CenturionFlop_Key()
    Until(IsDown, 2)
    wait(0.1)
    x, y, z = Body()
    wait(2)
    x2, y2, z2 = Body()
    Check(x and x2 and Far(x, y, z, x2, y2, z2) < 0.6, "from a stand he falls where he stood")
    Shot("fell over")
    CenturionFlop_Key()
    wait(0.3)
    Check(not IsDown(), "the key itself gets him up too")
end

function acts.keys()
    Command(".gm on")
    Command(".go xyz " .. FLAT)
    wait(7)
    local said
    hooksecurefunc(UIErrorsFrame, "AddMessage", function(_, text) said = said or tostring(text) end)
    local function Flop(what)
        CenturionFlop_Key()
        local down = Until(IsDown, 2)
        Check(down, "limp before " .. what)
        return down
    end
    -- Rolling: he runs forward, goes limp with the key held, and a second key ends it before he lies still.
    Secure("MoveForwardStart()")
    wait(0.7)
    if Flop("a key while rolling") then
        wait(0.3)
        Check(IsDown(), "the held key alone leaves him down")
        Secure("StrafeLeftStart()")
        wait(0.1)
        Check(not IsDown(), "strafing gets him up while he still rolls")
    end
    Secure("StrafeLeftStop() MoveForwardStop()")
    wait(0.8)
    for _, key in ipairs({ "MoveForward", "MoveBackward", "StrafeLeft", "StrafeRight", "TurnLeft", "TurnRight" }) do
        if Flop(key) then
            wait(1.2)
            Check(IsDown(), "he stays down before " .. key)
            local x, y, z = MadosQAMovement()
            local facing = GetPlayerFacing()
            Secure(key .. "Start()")
            wait(0.1)
            Check(not IsDown(), key .. " gets him up")
            wait(0.6)
            local x2, y2, z2 = MadosQAMovement()
            local turned = math.abs(GetPlayerFacing() - facing)
            Secure(key .. "Stop()")
            if key:find("Turn") then
                Check(turned > 0.2, ("%s turns him at once (%.2f)"):format(key, turned))
            else
                Check(Far(x, y, z, x2, y2, z2) > 0.8, ("%s moves him at once (%.1f yd)"):format(key, (Far(x, y, z, x2, y2, z2))))
            end
            Check(not Body(), "the body is gone after " .. key)
            wait(0.5)
        end
    end
    Check(not said, "no words on the screen: " .. tostring(said))
end

function acts.refused()
    Command(".go xyz 1781.4 352.0 -62.2 0 1.6")
    wait(8)
    Command(".gm off")
    wait(0.5)
    CenturionFlop_Key()
    Until(IsDown, 2)
    Check(IsDown(), "down again")
    Secure("TargetUnit(\"Expert's Training Dummy\")")
    Command(".damage 1")
    wait(0.3)
    Secure("StartAttack()")
    local up, seconds = Until(function() return not IsDown() end, 6)
    Check(up, ("a fight gets him up after %.1f s"):format(seconds))
    wait(1)
    Log("in combat: " .. tostring(UnitAffectingCombat("player")))
    if UnitAffectingCombat("player") then Check(CenturionFlop() == "combat" and not IsDown(), "refused in a fight") end
    Secure("StopAttack() ClearTarget()")
    Command(".gm on")
    Command(".combatstop")
end

local function Roll(name, place)
    Command(".gm on")
    Command(".go xyz " .. place)
    wait(6)
    CameraZoomOut(9)
    wait(1.5)
    Burst(name, 9)
    wait(0.5)
    CenturionFlop_Key()
    Until(IsDown, 2)
    wait(0.1)
    local x, y, z = Body()
    Check(x, "the body is drawn on the " .. name)
    if not x then return end
    local lx, ly, lz, hops, worst = x, y, z, 0, 0
    for _ = 1, 170 do
        wait(0.05)
        local nx, ny, nz, _, away = Body()
        if not nx then break end
        worst = math.max(worst, away or 0)
        if Rests() then break end
        lx, ly, lz = nx, ny, nz
    end
    local far, down = Far(x, y, z, lx, ly, lz)
    Check(far > 6 and down < -3, name .. (": rolled %.1f yd along and %.1f yd down%s; the hips were %.2f yd off at most"):format(far, -down, Rests() and " and lies still" or ", still rolling", worst))
    Shot("at the bottom")
    wait(0.5)
    Secure("JumpOrAscendStart()")
    wait(0.5)
    Check(not IsDown(), "up again")
end
function acts.hill() Roll("hill", HILL) end
function acts.stairs() Roll("stairs", STAIRS) end

function acts.looks()
    Command(".gm on")
    Command(".go xyz " .. VIEW)
    wait(8)
    CenturionFlop_Key()
    CenturionFlop_Key()
    CameraZoomIn(20)
    CameraZoomOut(7)
    wait(2)
    for mode = 0, 4 do
        SetCVar("sillyGraphics", mode)
        wait(1)
        Log(("mode %s: %.0f frames a second"):format(GetCVar("sillyGraphics"), GetFramerate()))
        Shot("look " .. mode)
        wait(0.6)
    end
    -- The PlayStation's corners jump as the camera moves.
    SetCVar("sillyGraphics", 1)
    Secure("MoveForwardStart()")
    wait(0.5)
    Burst("wobble", 2)
    wait(2.2)
    Secure("MoveForwardStop()")
    SetCVar("sillyGraphics", 0)
    if CenturionFlop_IsDown() then CenturionFlop() end      -- up again: whoever tests after this wants him on his feet
    wait(1)
end

local script = coroutine.create(function()
    wait(4)
    Command(".gm on")
    wait(1)
    if UnitIsDeadOrGhost("player") then     -- another test left him so
        Command(".revive")
        wait(3)
        Check(not UnitIsDeadOrGhost("player"), "he was dead and lives again")
    end
    for _, name in ipairs({ "refused", "flat", "keys", "hill", "looks", "stairs" }) do
        if not FLOP_ONLY or (","..FLOP_ONLY..","):find(","..name..",", 1, true) then
            Log("act " .. name)
            acts[name]()
            wait(0.5)
        end
    end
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
    if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(seconds)) ForceQuit() end
    pause = seconds or 0
end)

MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
