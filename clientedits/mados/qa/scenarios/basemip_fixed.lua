-- The fix: hdBaseMipLive 0 (default). baseMip 1 is kept for the next start; nothing is dropped live.
-- Shots: 01 02 before, 03 04 after baseMip 1. Leaves baseMip 1 saved for basemip_restart.lua.
MadosSelfTestScenario = {
    {"wait", 25}, {"hideui"}, {"zoom", -50}, {"wait", 5},
    {"shot", "before 1"}, {"wait", 3}, {"shot", "before 2"},
    {"cvar", "baseMip", "1"},
    {"wait", 10}, {"shot", "after 1"}, {"wait", 5}, {"shot", "after 2"},
    {"quit"},
}
