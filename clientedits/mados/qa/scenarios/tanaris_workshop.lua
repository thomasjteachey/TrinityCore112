-- Is the War for Tanaris' Goblin Workshop solid? Run with tanaris_workshop_drive.sh, which starts the match, moves the
-- player to flat sand and builds a workshop 45 yd ahead, its gate toward them:
--   -Map 1 -Place '-7100,-3770,9,0' -Sql scenarios\tanaris_workshop_setup.sql -TimeoutSeconds 100
-- and run tanaris_workshop_cleanup.sql through ~/wq.sh afterwards. Flat sand matters: on a slope the building hangs in the
-- air on one side and the player runs under it, solid or not.
-- A  runs at the front wall, 20 yd left of the gate: must stop in front of it
-- B  runs in through the gate (its middle is 6 yd left of the centre line): must get in, and not come out behind the building
-- C  strafes left inside: must stop at the side wall
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict. ahead/side = yards from the building's centre.
local AHEAD = 45
local function Log(text) table.insert(MadosSelfTestLog, "WS " .. text) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(what, ok, detail) Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(detail))) end

local origin
local function At()
    local _, facing, _, x, y = MadosQAPadState()
    return x, y, facing
end
-- yards past the workshop's centre along the first facing, and to its left
local function Rel()
    local x, y = At()
    local dx, dy = x - origin.x, y - origin.y
    return dx * math.cos(origin.o) + dy * math.sin(origin.o) - AHEAD, dy * math.cos(origin.o) - dx * math.sin(origin.o)
end

local function Again(name, limit, giveUp)
    local steps, at = MadosSelfTestScenario
    for index, step in ipairs(steps) do if step[2] == name then at = index end end
    giveUp.tries = (giveUp.tries or 0) + 1
    if giveUp.tries < limit then
        table.insert(steps, at + 1, {"wait", 2}); table.insert(steps, at + 2, {"run", name})
    else
        Log("gave up: " .. name); table.insert(steps, at + 1, {"shot", "gave up"}); table.insert(steps, at + 2, {"quit"})
    end
end
local match, building = {}, {}
function WsMatch()
    if not (CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown()) then return Again("WsMatch()", 20, match) end
    local x, y, o = At()
    origin = { x = x, y = y, o = o }
    Log(("in the match at %.1f %.1f facing %.2f"):format(x, y, o))
end
function WsBuilding()
    if not origin then return end   -- WsMatch gave up
    MadosQASecure("TargetUnit('Goblin Workshop')")
    if UnitName("target") ~= "Goblin Workshop" then return Again("WsBuilding()", 25, building) end
    local x, y, o = At()   -- the start gates may have moved the player
    origin = { x = x, y = y, o = o }
    Log(("workshop up; at %.1f %.1f facing %.2f"):format(x, y, o))
end

local trace, tracing, nextAt = {}, false, 0
local tracer = CreateFrame("Frame")
tracer:SetScript("OnUpdate", function()
    if tracing and GetTime() >= nextAt then
        nextAt = GetTime() + 0.5
        table.insert(trace, ("%.0f/%.0f"):format(Rel()))
    end
end)
function WsMove(what) trace, tracing = {}, true; MadosQASecure(what .. "Start()") end
function WsStop(what, tag)
    MadosQASecure(what .. "Stop()"); tracing = false
    local ahead, side = Rel()
    Log(("%s: ahead %.1f side %.1f, path %s"):format(tag, ahead, side, table.concat(trace, " ")))
end
function WsFront() local a, s = Rel(); Check("front wall stops the run", a < -15 and a > -35, ("ahead %.1f side %.1f"):format(a, s)) end
function WsBack() local a, s = Rel(); Check("in through the gate, stopped inside", a > -10 and a < 32, ("ahead %.1f side %.1f"):format(a, s)) end
function WsSide() local a, s = Rel(); Check("side wall stops the strafe", s < 34, ("ahead %.1f side %.1f"):format(a, s)) end

MadosSelfTestScenario = {
    {"wait", 3}, {"run", "WsMatch()"}, {"run", "WsBuilding()"}, {"wait", 2}, {"zoom", 15}, {"wait", 1}, {"shot", "workshop"},
    {"run", "WsMove('StrafeLeft')"}, {"wait", 2.9}, {"run", "WsStop('StrafeLeft', 'aside')"},
    {"run", "WsMove('MoveForward')"}, {"wait", 5}, {"run", "WsStop('MoveForward', 'A')"}, {"run", "WsFront()"}, {"shot", "front wall"},
    {"run", "WsMove('MoveBackward')"}, {"wait", 2}, {"run", "WsStop('MoveBackward', 'back off')"},
    {"run", "WsMove('StrafeRight')"}, {"wait", 1.9}, {"run", "WsStop('StrafeRight', 'to the gate')"},
    {"run", "WsMove('MoveForward')"}, {"wait", 11}, {"run", "WsStop('MoveForward', 'B')"}, {"run", "WsBack()"}, {"shot", "back wall"},
    {"run", "WsMove('StrafeLeft')"}, {"wait", 6}, {"run", "WsStop('StrafeLeft', 'C')"}, {"run", "WsSide()"}, {"shot", "side wall"},
    {"quit"},
}
