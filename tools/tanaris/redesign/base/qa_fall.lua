-- Four fighters, four shooters and four healers against the enemy's only Core, until it falls and the match with it. The time is in drive.log.
-- qa_run.sh fall: qa_common.lua, qa_setup.sql and qa_fall_drive.sh.
function AtHorde() Until("AtHorde()", function() local x = At(); return x and x > -7400 end, 60) end
function Over() Until("Over()", function() return GetBattlefieldWinner() ~= nil end, 200) end
function Won() Check("the last Core fell, and the war is won", GetBattlefieldWinner() ~= nil, tostring(GetBattlefieldWinner())) end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"run", "AtHorde()"}, {"wait", 25}, {"shot", "at the enemy Core"}, {"wait", 30}, {"shot", "its health"}, {"run", "Over()"}, {"run", "Won()"}, {"wait", 2}, {"shot", "won"}, {"quit"} }
