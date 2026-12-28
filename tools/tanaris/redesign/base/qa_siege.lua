-- The Goblin Workshop and the Forge: hiring bombardiers, one add-on instead of two, the Forge's first step, and the buffs that come of it.
-- qa_run.sh siege: qa_common.lua, qa_setup.sql and qa_siege_drive.sh.
function Buff(name) local n = 0; for i = 1, 40 do for b = 1, 40 do local has = UnitBuff("raid" .. i, b); if not has then break end; if has == name then n = n + 1 end end end; return n end
function Wears(name) Until("Wears('" .. name .. "')", function() return Buff(name) > 0 end, 40) end
function Worn(name, least) Check(name .. " on the soldiers", Buff(name) >= least, Buff(name)) end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 4}, {"zoom", 20}, {"run", "Next(1)"}, {"wait", 4}, {"shot", "the workshop"}, {"run", "Run()"}, {"wait", 5}, {"run", "Halt()"}, {"wait", 0.5},
    {"run", "Target('Goblin Workshop')"}, {"run", "Board()"}, {"wait", 2}, {"run", "Aboard(1)"}, {"wait", 1}, {"run", "Seated('Goblin Workshop', '95547')"},
    {"run", "Press(2, 4, 'enter') Tip('one add-on', 'Second Yard')"}, {"run", "Bar(1)"}, {"wait", 1.6}, {"run", "Bar(1)"}, {"wait", 1.6}, {"run", "Hired('Goblin Workshop', '17.17')"}, {"shot", "in the workshop"},
    {"run", "GameTooltip:Hide()"}, {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5}, {"run", "Out('Goblin Workshop')"}, {"run", "Run()"}, {"wait", 2}, {"run", "Halt()"}, {"run", "Free('Goblin Workshop')"},
    {"run", "Wears('Goblin Explosives')"}, {"run", "Worn('Goblin Explosives', 1)"}, {"shot", "bombardiers"}, {"run", "Next(2)"}, {"wait", 3}, {"run", "Press(3, 4)"}, {"wait", 1}, {"shot", "the Forge's page"},
    {"run", "Press(2, 1, 'enter') Tip('the first weapons', 'Sharp Weapons')"}, {"run", "Press(2, 1)"}, {"wait", 2}, {"shot", "it is taught"}, {"run", "Wears('Sharp Weapons')"}, {"run", "Worn('Sharp Weapons', 1)"}, {"shot", "taught"}, {"quit"} }
