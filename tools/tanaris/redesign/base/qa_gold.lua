-- The gold mines: the peons at work, training one in the Core, a second Core beside a free mine, and what the console says of it all.
-- qa_run.sh gold: qa_common.lua, qa_setup.sql and qa_gold_drive.sh.
function OnMine() Until("OnMine()", function() local x = At(); return x and x > -8700 and x < -8560 end, 60) end
function AtCore() Until("AtCore()", function() local x = At(); return x and x < -9300 end, 60) end
function Mines(what, wanted) Check(what, (last.M or ""):find(wanted) ~= nil, last.M) end
function Cores(what, wanted) local own, enemy = (last.S or ""):match(":(%d+):(%d+):%d+$"); Check(what, own == wanted, (own or "none") .. " and " .. (enemy or "none") .. " of theirs") end
function CoresAt(wanted) Until("CoresAt('" .. wanted .. "')", function() return (last.S or ""):match(":(%d+):%d+:%d+$") == wanted end, 150) end
function AtHorde() Until("AtHorde()", function() local x = At(); return x and x > -7400 end, 60) end
function Over() Until("Over()", function() return GetBattlefieldWinner() ~= nil end, 150) end
function Won() Check("the last Core fell, and the war is won", GetBattlefieldWinner() ~= nil, tostring(GetBattlefieldWinner())) end
function Clicked() local _, n = (last.B or ""):gsub("K,", ""); Check("the click put up a second Core", n == 2, last.B); PetMoveTo('aim'); PetMoveTo('hover') end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 12}, {"zoom", 25}, {"wait", 1}, {"shot", "home"},
    {"run", "Mines('five peons at the home mine', '^RTS:M:%-9345,%-3018,%d+,O,5;')"},
    {"run", "Press(1, 3)"}, {"wait", 0.5}, {"run", "Press(1, 4, 'enter') Tip('another Core has a price in gold', '400 gold')"}, {"wait", 0.5}, {"shot", "Core page"}, {"run", "Press(4, 4)"}, {"run", "GameTooltip:Hide()"},
    {"run", "AtCore()"}, {"wait", 1}, {"run", "Target('Alliance Core')"}, {"run", "Board()"}, {"wait", 3}, {"run", "Seated('Alliance Core', '95542')"}, {"run", "TipOf(1)"}, {"wait", 0.5}, {"shot", "in the Core"}, {"run", "Bar(1)"}, {"wait", 1.6},
    {"run", "Hired('Alliance Core', '12')"}, {"run", "Orders()"}, {"shot", "a peon in training"}, {"wait", 14}, {"run", "Mines('and a sixth', '^RTS:M:%-9345,%-3018,%d+,O,6;')"}, {"run", "GameTooltip:Hide()"},
    {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5}, {"run", "Out('Alliance Core')"}, {"wait", 10}, {"shot", "peons at work"},
    {"run", "OnMine()"}, {"wait", 3}, {"shot", "a guarded mine"},
    {"run", "Aim(95510, -8670, -2795, 14.4)"}, {"wait", 1.5}, {"run", "Aimed('beside the mine, its camp standing', 'The camp that guards this mine has to fall first.')"}, {"shot", "guarded"}, {"wait", 6},
    {"run", "Mines('the camp has fallen', ';%-8639,%-2787,%d+,N,0')"}, {"run", "Aimed('beside it', nil)"}, {"shot", "a second Core, preview"},
    {"run", "PetMoveTo('hover', -8700, -2830, 17.9)"}, {"wait", 1}, {"run", "Aimed('away from the mine', 'A Core must stand beside a gold mine.')"},
    {"run", "PetMoveTo('hover', -8655, -2791, 15.4)"}, {"wait", 1}, {"run", "Aimed('on the mine', 'That is too close to the gold mine.')"}, {"shot", "too close"},
    {"run", "PetMoveTo('click', -8670, -2795, 14.4)"}, {"wait", 5.5}, {"run", "Clicked()"}, {"run", "Cores('one going up does not count', '1')"}, {"shot", "going up"},
    {"run", "CoresAt('2')"}, {"run", "Cores('two Cores', '2')"}, {"wait", 18}, {"shot", "peons at the second mine"},
    {"run", "Mines('peons there', ';%-8639,%-2787,%d+,O,[1-8]')"}, {"wait", 1}, {"shot", "the second Core falls"}, {"run", "CoresAt('1')"}, {"run", "Cores('one fell, and the war goes on', '1')"}, {"wait", 1}, {"shot", "one Core left"},
    {"run", "AtHorde()"}, {"wait", 12}, {"shot", "at the enemy Core"}, {"wait", 25}, {"shot", "its health"}, {"run", "Over()"},
    {"run", "Won()"}, {"wait", 2}, {"shot", "won"}, {"quit"} }
