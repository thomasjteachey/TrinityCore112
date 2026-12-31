-- The world's part of charfight_logout.ps1: in, and out again at once. Nobody logs out of a fight, so .gm on first.
MadosSelfTestScenario = {
    {"wait", 2}, {"run", "SendChatMessage('.gm on', 'SAY')"}, {"wait", 1}, {"run", "SendChatMessage('.gm off', 'SAY') Logout()"}, {"wait", 40}, {"quit"},
}
