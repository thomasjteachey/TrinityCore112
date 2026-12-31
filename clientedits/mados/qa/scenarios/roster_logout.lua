-- The world and back to the character screen, where roster_back.lua goes on:
--   $env:MADOS_DEV_GLUE_AFTER_WORLD = 1
--   run_qa.ps1 -Exe <build> -Profile <roster.ps1's> -Scenario roster_logout.lua -GlueScript roster_back.lua
MadosSelfTestScenario = {
    {"wait", 8},
    {"shot", "in the world"},
    {"run", "Logout()"},
    {"wait", 60},
    {"quit"},
}
