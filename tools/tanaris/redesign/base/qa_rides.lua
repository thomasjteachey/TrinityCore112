-- Climbing into every building that trains and hiring from its own bar. qa_run.sh rides: qa_common.lua, qa_setup.sql and qa_rides_drive.sh.
-- The building sat in takes that add-on (1 or 2).
function Fitted(name, wanted) local id = tostring(tonumber(UnitGUID("vehicle"):sub(-6), 16)); Check(name .. " is being fitted", (last.W or ""):find(id .. ",100,%-,0,0,0," .. wanted .. ",%d") ~= nil, last.W) end
-- Which of the war's buffs the soldiers of the raid wear.
function Buffs()
    local seen, n = {}, 0
    for i = 1, 40 do for b = 1, 40 do local name = UnitBuff("raid" .. i, b); if not name then break end; seen[name] = (seen[name] or 0) + 1 end end
    for _, name in ipairs({ "Elite", "Holds the Line", "Hunts Casters", "Breaks Armour", "Sharp Weapons", "Goblin Explosives" }) do Check("somebody has " .. name, seen[name], tostring(seen[name])) end
end
local S = { {"wait", 5}, {"run", "Started()"}, {"wait", 6}, {"shot", "main page"}, {"run", "Press(1, 4, 'enter') Tip('a locked building', 'second tier')"},
    {"run", "Press(1, 3)"}, {"wait", 0.5}, {"run", "Press(2, 4, 'enter') Tip('the Core page', 'Second tier')"}, {"shot", "Core page"}, {"run", "Press(4, 4)"}, {"zoom", 20} }
for index, hall in ipairs({ { "Barracks", "95533 95534 95543", "3.4" }, { "Lodge", "95535 95536 95544", "5.6.14" }, { "Sanctum", "95537 95538 95545", "7.8" }, { "Temple", "95539 95540 95541 95546", "9.10.11" }, { "Goblin Workshop", "95547", "17" } }) do
    local name, bars, wanted = unpack(hall)
    for _, step in ipairs({ {"run", "Next(" .. index .. ")"}, {"wait", 5}, {"run", "Run()"}, {"wait", 5}, {"run", "Halt()"}, {"wait", 0.5}, {"run", "Target('" .. name .. "')"}, {"run", "Board()"}, {"wait", 2}, {"run", "Aboard(" .. index .. ")"}, {"wait", 1},
        {"run", "Seated('" .. name .. "', '" .. bars .. "')"},
        index < 3 and {"run", "Press(" .. index + 1 .. ", 4)"} or {"wait", 0}, {"wait", index < 3 and 1.5 or 0}, index < 3 and {"run", "Fitted('" .. name .. "', " .. index .. ")"} or {"wait", 0},
        index < 3 and {"shot", "an add-on"} or {"wait", 0}, {"wait", index < 3 and 4 or 0}, {"run", "Bar(1)"}, {"wait", 1.6}, {"run", "Bar(2)"}, {"wait", 1.6}, {"run", (index == 4 or index == 2) and "Bar(3)" or "TipOf(1)"}, {"wait", 1.6},
        {"run", "Orders()"}, {"run", "Hired('" .. name .. "', '" .. wanted .. "')"}, {"shot", "in the " .. name}, {"run", "GameTooltip:Hide()"}, {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5},
        {"run", "Out('" .. name .. "')"}, {"shot", "out of the " .. name}, {"run", "Run()"}, {"wait", 2}, {"run", "Halt()"}, {"run", "Free('" .. name .. "')"} }) do table.insert(S, step) end
end
for _, step in ipairs({ {"wait", 14}, {"run", "Buffs()"}, {"shot", "soldiers"}, {"wait", 8}, {"shot", "at the Core"}, {"quit"} }) do table.insert(S, step) end
MadosSelfTestScenario = S
