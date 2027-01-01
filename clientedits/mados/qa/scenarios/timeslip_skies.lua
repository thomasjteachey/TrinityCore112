-- The skies events may put over somebody (custom_atmosphere.cpp), one after the other on the Hillsbrad road; then the looks.
-- On the War for Tanaris test realm (rts-qa.ps1): -Map 0 -Place '-426,-684,56,0.85'. A GM character.
local function say(text) return {"run", string.format("SendChatMessage(%q, 'SAY')", text)} end
local steps = { {"wait", 22}, say(".gm off"), {"hideui"}, {"zoom", -50}, {"wait", 1}, {"zoom", 9}, {"wait", 3}, {"shot", "plain"} }
for _, light in ipairs({ 455, 747, 745, 784, 584, 596, 643, 519, 1243, 1239 }) do
    table.insert(steps, say(".mood show Madosprobe " .. light))
    table.insert(steps, {"wait", 4})
    table.insert(steps, {"shot", "light " .. light})
end
for _, step in ipairs({ say(".mood off Madosprobe"), {"wait", 4}, {"shot", "plain again"}, {"zoom", -50}, {"wait", 1}, {"zoom", 4} }) do table.insert(steps, step) end
for _, look in ipairs({ 22650, 17327, 44816, 44823 }) do      -- on themselves, with nobody targeted
    table.insert(steps, say(".mood look " .. look .. " 4"))
    table.insert(steps, {"wait", 2.5})
    table.insert(steps, {"shot", "look " .. look})
    table.insert(steps, {"wait", 3})
end
table.insert(steps, {"shot", "themselves again"})
table.insert(steps, {"quit"})
MadosSelfTestScenario = steps
