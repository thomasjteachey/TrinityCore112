-- What cloth and hair physics costs (client: clothPhysics) in a crowd: Orgrimmar's Valley of Strength, where most
-- citizens wear robes, tabards and long hair. Run with -Place '1629.4,-4373.4,31.5,3.5' -Map 1.
-- Logs microseconds a character and frame, how many had it, and the frame rate with the setting off and full, in turn.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f CLOTH %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local since, frames
function CostStart(value)
    SetCVar("clothPhysics", value)
end
function CostCount()
    MadosQAClothCost()
    since, frames = GetTime(), 0
end
function CostTold()
    local seconds = GetTime() - since
    local each, runs, active, near, wind = MadosQAClothCost()
    Log(("clothPhysics %s: %.1f frames a second, %.2f ms a frame; %d characters near enough, %d swinging, %.1f us each, %.0f us a frame together; wind %.1f yd/s")
        :format(GetCVar("clothPhysics"), frames / seconds, 1000 * seconds / frames, near, active, each, each * runs / frames, wind))
end
CreateFrame("Frame"):SetScript("OnUpdate", function() frames = (frames or 0) + 1 end)

MadosSelfTestScenario = { {"wait", 1}, {"cvar", "maxFPS", "0"}, {"cvar", "maxfpsbk", "0"}, {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 12}, {"shot", "crowd"} }
for round = 1, 4 do
    for _, value in ipairs({ "0", "1" }) do
        table.insert(MadosSelfTestScenario, {"run", ("CostStart('%s')"):format(value)})
        table.insert(MadosSelfTestScenario, {"wait", 2})
        table.insert(MadosSelfTestScenario, {"run", "CostCount()"})
        table.insert(MadosSelfTestScenario, {"wait", 6})
        table.insert(MadosSelfTestScenario, {"run", "CostTold()"})
    end
end
table.insert(MadosSelfTestScenario, {"shot", "end"})
table.insert(MadosSelfTestScenario, {"quit"})
