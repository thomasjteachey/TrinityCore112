-- Run with -KeepConfig after basemip_fixed.lua: the saved baseMip 1 applies at startup. Shots 01 02.
MadosSelfTestScenario = {
    {"wait", 25}, {"hideui"}, {"zoom", -50}, {"wait", 5},
    {"run", "print('baseMip at start', GetCVar('baseMip'))"},
    {"shot", "start 1"}, {"wait", 3}, {"shot", "start 2"},
    {"quit"},
}
