-- What the kill cam's recording costs with a crowd on screen (client: killCam, off by default): Orgrimmar's Valley of
-- Strength, off and on in turn, four rounds; the frame time of each.
--   -Place '1629.4,-4373.4,31.5,3.5' -Map 1 -TimeoutSeconds 150
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f KILLCAMCOST %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local state, since, times = "0", 0, {}
local total = { ["0"] = { 0, 0 }, ["1"] = { 0, 0 } }
function CostStart()
    since, times = GetTime(), {}
end
function CostTold()
    local seconds, frames = GetTime() - since, #times
    table.sort(times)
    total[state][1], total[state][2] = total[state][1] + seconds, total[state][2] + frames
    Log(("killCam %s: %.3f ms a frame, middle %.3f, slowest of 100 %.3f, %d frames"):format(GetCVar("killCam"), 1000 * seconds / frames,
        1000 * times[math.floor(frames / 2) + 1], 1000 * times[math.floor(frames * 0.99) + 1], frames))
end
function CostSet(value)
    state = value
    SetCVar("killCam", value)
end
function CostTotal()
    Log(("CHECK %s the kill cam is off unless switched on (default %s)"):format(GetCVarDefault("killCam") == "0" and "ok" or "FAIL", tostring(GetCVarDefault("killCam"))))
    local off, on = 1000 * total["0"][1] / total["0"][2], 1000 * total["1"][1] / total["1"][2]
    Log(("CHECK %s all rounds: off %.3f ms, on %.3f ms, %+.3f ms"):format(on - off < 0.5 and "ok" or "FAIL", off, on, on - off))
end
CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed)
    times[#times + 1] = elapsed
end)

local S = { {"wait", 1}, {"cvar", "maxFPS", "0"}, {"cvar", "maxfpsbk", "0"}, {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 12} }
for _ = 1, 4 do
    for _, value in ipairs({ "0", "1" }) do
        for _, step in ipairs({ {"run", ("CostSet('%s')"):format(value)}, {"wait", 2}, {"run", "CostStart()"}, {"wait", 5}, {"run", "CostTold()"} }) do
            table.insert(S, step)
        end
    end
end
table.insert(S, {"run", "CostTotal()"})
table.insert(S, {"run", "Screenshot()"})
table.insert(S, {"wait", 1})
table.insert(S, {"quit"})
MadosSelfTestScenario = S
