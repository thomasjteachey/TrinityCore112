-- Claude AUTOHD. Run with -KeepConfig on a profile whose Config.wtf says SET madosAutoDetect "1": the client then
-- detects at startup and the "seed" lines show what it set. The scenario next spoils a few settings, presses
-- Auto Detect ("preview": nothing is saved yet) and Okay ("button": the detected level's values are saved).
local names = "madosAutoDetect farclip extShadowQuality hdShadowFarEvery hdCataViewDistance hdCataViewQuality"
    .. " hdCataViewFar hdObjDist hdLitObjDist hdLvQuality hdLvLamps hdLvLampCount hdLvSpells hdLvSpellGain"
    .. " hdAO hdAOQuality hdAOStrength hdSunShadows hdSunQuality hdSunStrength hdSunContact hdSunContactStrength"
    .. " hdBloom hdBloomStrength hdRays hdRaysStrength hdPointLights hdPointLightStrength hdFogDensity hdParticles"
    .. " hdGradeStrength hdCataViewInfo"
function MadosQADump(tag)
    for name in names:gmatch("%S+") do
        table.insert(MadosSelfTestLog, tag .. " " .. name .. " = " .. tostring(GetCVar(name)))
    end
end
MadosSelfTestScenario = {
    {"wait", 20}, {"run", "MadosQADump('seed')"},
    {"cvar", "farclip", "1277"}, {"cvar", "hdCataViewFar", "1583"}, {"cvar", "hdLvLamps", "0"},
    {"cvar", "hdLvLampCount", "256"}, {"cvar", "hdAOQuality", "0"}, {"cvar", "hdBloomStrength", "5"},
    {"cvar", "hdObjDist", "2"}, {"cvar", "hdRays", "0"},
    {"wait", 2}, {"run", "MadosQADump('spoiled')"},
    {"run", "VideoOptionsFrame:Show()"}, {"wait", 2},
    {"run", "VideoOptionsFrameAutoDetect:Click()"}, {"wait", 1}, {"run", "MadosQADump('preview')"},
    {"shot", "auto detect preview"},
    {"run", "VideoOptionsFrameOkay:Click()"}, {"wait", 6}, {"run", "MadosQADump('button')"},
    {"quit"},
}
