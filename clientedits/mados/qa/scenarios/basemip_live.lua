-- Reproduce: the old live baseMip drop (hdBaseMipLive 1). Shots: 01 02 before, 03 04 after baseMip 1, 05 after baseMip 0.
MadosSelfTestScenario = {
    {"wait", 25}, {"hideui"}, {"zoom", -50}, {"wait", 5},
    {"shot", "before 1"}, {"wait", 3}, {"shot", "before 2"},
    {"cvar", "hdBaseMipLive", "1"}, {"cvar", "baseMip", "1"},
    {"wait", 10}, {"shot", "after 1"}, {"wait", 5}, {"shot", "after 2"},
    {"cvar", "baseMip", "0"}, {"wait", 10}, {"shot", "back to 0"},
    {"quit"},
}
