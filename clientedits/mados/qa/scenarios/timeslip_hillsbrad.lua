-- The time slip of Hillsbrad from the first bell to the last word (custom_timeslip_scenes.inl), with an answer given.
-- On the War for Tanaris test realm (rts-qa.ps1): -Map 0 -Place '-424,-672,56,0.45' -Sql tools/timeslip/world.sql, with
-- Centurion.Timeslip.Enable = 1 on that realm. A GM character.
local function say(text) return {"run", string.format("SendChatMessage(%q, 'SAY')", text)} end
MadosSelfTestScenario = {
    {"wait", 22}, say(".gm off"), {"run", "SetView(2) SetView(2)"}, {"wait", 1.5}, {"zoom", 4}, {"wait", 2}, {"shot", "before"},
    say(".timeslip start hillsbrad Madosprobe"),
    {"wait", 2}, {"shot", "the sky turns"}, {"wait", 3}, {"shot", "the past"}, {"wait", 6}, {"shot", "the column"},
    {"wait", 7}, {"shot", "stand where you are"}, {"wait", 7}, {"shot", "what they make of it"},
    {"wait", 6}, say("It is the fashion where I live."),
    {"wait", 4}, {"shot", "near Stromgarde"}, {"wait", 12}, {"shot", "forty-one"}, {"wait", 12}, {"shot", "march"},
    {"wait", 10}, {"shot", "tobin"}, {"wait", 11}, {"shot", "getting dark"},
    {"wait", 1.5}, {"shot", "the end 1"}, {"wait", 1.5}, {"shot", "the end 2"}, {"wait", 3}, {"shot", "now again"},
    {"wait", 6}, {"shot", "same clothes"}, {"wait", 14}, {"shot", "the house"}, {"wait", 9}, {"shot", "up the road"},
    {"quit"},
}
