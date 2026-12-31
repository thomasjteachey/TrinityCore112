-- Into the world and out again at once; charfight_fixes.lua goes on from the character list.
MadosSelfTestScenario = {
    {"wait", 6}, {"run", "SendChatMessage('.gm on', 'SAY')"}, {"wait", 2}, {"run", "SendChatMessage('.gm off', 'SAY') Logout()"}, {"wait", 60}, {"quit"},
}
