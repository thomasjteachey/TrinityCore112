-- Another sky has to come off whatever becomes of whoever is under it: a walk out of the zone, a death, a teleport to another
-- map. And a time slip when they are teleported out of it. Server.log says why each came off (scripts.atmosphere, .timeslip).
-- On the War for Tanaris test realm (rts-qa.ps1): -Map 0 -Place '-424,-672,56,0.45'. A GM character.
local function say(text) return {"run", string.format("SendChatMessage(%q, 'SAY')", text)} end
MadosSelfTestScenario = {
    {"wait", 20}, say(".gm off"), {"run", "SetView(2) SetView(2)"}, {"wait", 1.5}, {"zoom", 4}, {"wait", 2},
    say(".mood show Madosprobe 643 5174"), {"wait", 4}, {"shot", "violet"},
    say(".go xyz -100 -520 80 0"), {"wait", 9}, {"shot", "still Hillsbrad"},
    say(".go xyz 490 -1290 90 0"), {"wait", 10}, {"shot", "Alterac plain"},
    say(".go xyz -418 -676 56 0 0.85"), {"wait", 9}, say(".mood show Madosprobe 643 5174"), {"wait", 4}, {"shot", "violet again"},
    {"run", "(MadosQASecure or MadosQARagdollSecure or RunScript)(\"TargetUnit('player')\")"}, {"wait", 1}, say(".die"), {"wait", 5}, {"shot", "dead and plain"}, say(".revive"), {"wait", 4},
    say(".mood show Madosprobe 643 5174"), {"wait", 3}, say(".go xyz -7100 -3770 9 1"), {"wait", 20}, {"shot", "Tanaris plain"},
    say(".go xyz -418 -676 56 0 0.85"), {"wait", 20}, {"shot", "back and plain"},
    say(".timeslip start hillsbrad Madosprobe"), {"wait", 11}, {"shot", "in the past"},
    say(".go xyz -7100 -3770 9 1"), {"wait", 20}, {"shot", "out of it"}, say(".timeslip status"), say(".mood list"), {"wait", 2},
    {"shot", "nothing left"}, {"quit"},
}
