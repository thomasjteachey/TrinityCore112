-- The skies events may put over somebody (custom_atmosphere.cpp), one after the other on the Hillsbrad road; then the looks.
-- On the War for Tanaris test realm (rts-qa.ps1): -Map 0 -Place '-426,-684,56,0.85'. A GM character.
local function say(text) return {"run", string.format("SendChatMessage(%q, 'SAY')", text)} end
local steps = { {"wait", 22}, say(".gm off"), {"hideui"}, {"run", "SetView(2) SetView(2)"}, {"wait", 1.5}, {"zoom", 4}, {"wait", 3}, {"shot", "plain"} }
for _, light in ipairs({ 455, 747, 745, 784, 584, 596, 643, 519, 1243, 1239 }) do
    table.insert(steps, say(".mood show Madosprobe " .. light))
    table.insert(steps, {"wait", 4})
    table.insert(steps, {"shot", "light " .. light})
end
for _, step in ipairs({ say(".mood off Madosprobe"), {"wait", 4}, {"shot", "plain again"}, {"run", "SetView(2) SetView(2)"}, {"wait", 1} }) do table.insert(steps, step) end
for _, look in ipairs({ 22650, 17327, 44816, 44823 }) do      -- on themselves, with nobody targeted
    table.insert(steps, say(".mood look " .. look .. " 4"))
    table.insert(steps, {"wait", 2.5})
    table.insert(steps, {"shot", "look " .. look})
    table.insert(steps, {"wait", 3})
end
table.insert(steps, {"shot", "themselves again"})
-- Whoever dies under one has the world back as it is.
for _, step in ipairs({ say(".mood show Madosprobe 643 5174"), {"wait", 4}, {"shot", "violet"}, {"run", "(MadosQASecure or MadosQARagdollSecure or RunScript)(\"TargetUnit('player')\")"}, {"wait", 1},
    say(".die"), {"wait", 5}, {"shot", "dead and plain"}, say(".mood list"), say(".revive"), {"wait", 2}, {"quit"} }) do table.insert(steps, step) end
MadosSelfTestScenario = steps
