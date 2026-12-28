-- The second moon, the Blue Child, which the original client draws fully transparent. Run with
--   -Map 603 -Place '2409.2,39.7,431.0,2.356' -Sql second_moon_setup.sql     (Ulduar, the Conservatory of Life)
-- and apply second_moon_cleanup.sql afterwards. Ulduar's clock stands at midnight; there the second moon is about
-- 35 degrees from straight up, to the north-west, on about one day in four (it goes round in 1.7 days).
-- In the open world it is up for some 8 hours out of 41, at any time of day.
-- The pictures are the verdict: looking up in first person, in five steps, and once round at the steepest.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f MOON %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

function MoonWhere()
    Log(("in %s, map level %s, game time %d:%02d"):format(tostring(GetInstanceInfo()), tostring(UnitLevel("player")), GetGameTime()))
end

MadosSelfTestScenario = { {"wait", 5}, {"run", "MoonWhere()"}, {"hideui"}, {"zoom", -50}, {"wait", 1}, {"shot", "level"} }
for i = 1, 5 do
    table.insert(MadosSelfTestScenario, {"run", "MoveViewDownStart(1)"})
    table.insert(MadosSelfTestScenario, {"wait", 0.17})
    table.insert(MadosSelfTestScenario, {"run", "MoveViewDownStop()"})
    table.insert(MadosSelfTestScenario, {"wait", 0.2})
    table.insert(MadosSelfTestScenario, {"shot", "up " .. i})
end
for i = 1, 3 do
    table.insert(MadosSelfTestScenario, {"run", "FlipCameraYaw(90)"})
    table.insert(MadosSelfTestScenario, {"wait", 0.3})
    table.insert(MadosSelfTestScenario, {"shot", "round " .. i * 90})
end
table.insert(MadosSelfTestScenario, {"quit"})
