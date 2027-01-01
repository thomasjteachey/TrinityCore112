-- Walks down the Hillsbrad road and is in the past, without any command. Centurion.Timeslip.Chance = 100; place it at
-- '-436.6,-581.2,54,5.02' of map 0, out of the scene's reach. Turn the slips off in the realm's settings meanwhile to see it end.
local function secure(code) return {"run", string.format("(MadosQASecure or MadosQARagdollSecure or RunScript)(%q)", code)} end
local steps = { {"wait", 20}, {"run", "SendChatMessage('.revive', 'SAY')"}, {"wait", 2}, {"run", "SendChatMessage('.gm off', 'SAY')"}, {"run", "SetView(2) SetView(2)"}, {"wait", 1.5}, {"zoom", 4}, {"wait", 2}, {"shot", "before"},
    secure("MoveForwardStart()"), {"wait", 4}, {"shot", "on the way"}, {"wait", 4}, secure("MoveForwardStop()"), {"shot", "there"} }
for i = 1, 10 do table.insert(steps, {"wait", 5}) table.insert(steps, {"shot", "slip " .. i}) end
table.insert(steps, {"quit"})
MadosSelfTestScenario = steps
