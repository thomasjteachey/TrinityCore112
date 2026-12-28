-- Climbing into every building that trains and hiring from its own bar. qa_run.sh rides: qa_common.lua, qa_setup.sql and qa_rides_drive.sh.
local S = { {"wait", 5}, {"run", "Started()"}, {"wait", 6}, {"shot", "main page"}, {"run", "Press(1, 4, 'enter') Tip('a locked building', 'second tier')"},
    {"run", "Press(1, 3)"}, {"wait", 0.5}, {"run", "Press(3, 4, 'enter') Tip('the Core page', 'Second tier')"}, {"shot", "Core page"}, {"run", "Press(4, 4)"}, {"zoom", 20} }
for index, hall in ipairs({ { "Barracks", "95533 95534", "3.4" }, { "Lodge", "95535 95536", "5.6" }, { "Sanctum", "95537 95538", "7.8" }, { "Temple", "95539 95540 95541", "9.10.11" } }) do
    local name, bars, wanted = unpack(hall)
    for _, step in ipairs({ {"run", "Next(" .. index .. ")"}, {"wait", 5}, {"run", "Run()"}, {"wait", 5}, {"run", "Halt()"}, {"wait", 0.5}, {"run", "Target('" .. name .. "')"}, {"run", "Board()"}, {"wait", 3},
        {"run", "Seated('" .. name .. "', '" .. bars .. "')"}, {"run", "Bar(1)"}, {"wait", 1.6}, {"run", "Bar(2)"}, {"wait", 1.6}, {"run", index == 4 and "Bar(3)" or "TipOf(1)"}, {"wait", 1.6},
        {"run", "Orders()"}, {"run", "Hired('" .. name .. "', '" .. wanted .. "')"}, {"shot", "in the " .. name}, {"run", "GameTooltip:Hide()"}, {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5},
        {"run", "Out('" .. name .. "')"}, {"shot", "out of the " .. name}, {"run", "Run()"}, {"wait", 2}, {"run", "Halt()"}, {"run", "Free('" .. name .. "')"} }) do table.insert(S, step) end
end
for _, step in ipairs({ {"wait", 14}, {"shot", "soldiers"}, {"wait", 8}, {"shot", "at the Core"}, {"quit"} }) do table.insert(S, step) end
MadosSelfTestScenario = S
